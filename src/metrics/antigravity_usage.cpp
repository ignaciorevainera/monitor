#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincred.h>
#include <winhttp.h>

#include <atomic>
#include <cstdlib>
#include <string>

#include "../app_version.h"
#include "antigravity_usage.h"

// shortcut: versiones de User-Agent fijadas a las de referencia; Google devuelve solo el pool 3p con otras, revisar cuando falle
namespace metrics {

namespace {

std::atomic<bool> g_agStop{ false };
SRWLOCK g_agLock = SRWLOCK_INIT;
AiUsage g_agCache{};
AiUsage g_agClaudeCache{};
HANDLE g_agWake = nullptr;
HANDLE g_agThread = nullptr;
std::atomic<HINTERNET> g_agActiveRequest{ nullptr };

unsigned long __stdcall AntigravityWorker(void*) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (;;) {
        if (g_agStop.load(std::memory_order_acquire)) break;
        AiUsage fetched{};
        AiUsage fetchedClaude{};
        FetchAntigravityUsage(fetched, fetchedClaude);
        AcquireSRWLockExclusive(&g_agLock);
        g_agCache = fetched;
        g_agClaudeCache = fetchedClaude;
        ReleaseSRWLockExclusive(&g_agLock);
        if (g_agStop.load(std::memory_order_acquire)) break;
        if (g_agWake) {
            WaitForSingleObject(g_agWake, 5 * 60 * 1000);
        } else {
            Sleep(5 * 60 * 1000);
        }
    }
    return 0;
}

void ZeroString(std::string& s) {
    if (!s.empty()) {
        SecureZeroMemory(&s[0], s.size());
        s.clear();
    }
}

void ZeroWString(std::wstring& s) {
    if (!s.empty()) {
        SecureZeroMemory(&s[0], s.size() * sizeof(wchar_t));
        s.clear();
    }
}

void ZeroCredential(AntigravityCredential& cred) {
    ZeroString(cred.accessToken);
    ZeroString(cred.refreshToken);
    cred.expiryUnixMs = 0;
}

AiError ErrorForStatus(int status) {
    if (status == 401) return AiError::Unauthorized;
    if (status == 403) return AiError::Forbidden;
    if (status == 429) return AiError::RateLimited;
    return AiError::Network;
}

long long NowUnixMs() {
    FILETIME ft{};
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER u{};
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return static_cast<long long>((u.QuadPart - 116444736000000000ULL) / 10000ULL);
}

bool ReadKeyringBlob(std::string& blob) {
    PCREDENTIALW cred = nullptr;
    if (!CredReadW(L"gemini:antigravity", CRED_TYPE_GENERIC, 0, &cred)) return false;
    bool ok = false;
    if (cred && cred->CredentialBlob && cred->CredentialBlobSize > 0) {
        const char* data = reinterpret_cast<const char*>(cred->CredentialBlob);
        const size_t size = cred->CredentialBlobSize;
        // go-keyring stores on Windows as UTF-8 (observed JSON starts with '{'); tolerate UTF-16LE too.
        if (size >= 2 && data[1] == '\0' && data[0] != '\0') {
            const wchar_t* wide = reinterpret_cast<const wchar_t*>(cred->CredentialBlob);
            const int len = static_cast<int>(size / sizeof(wchar_t));
            const int utf8Len = WideCharToMultiByte(CP_UTF8, 0, wide, len, nullptr, 0, nullptr, nullptr);
            if (utf8Len > 0) {
                blob.assign(static_cast<size_t>(utf8Len), '\0');
                WideCharToMultiByte(CP_UTF8, 0, wide, len, &blob[0], utf8Len, nullptr, nullptr);
                ok = !blob.empty();
            }
        } else {
            blob.assign(data, size);
            ok = !blob.empty();
        }
        SecureZeroMemory(cred->CredentialBlob, cred->CredentialBlobSize);
    }
    if (cred) CredFree(cred);
    return ok;
}

bool HttpPost(const wchar_t* host, const wchar_t* path, const std::wstring& userAgent,
              const std::wstring& bearer, const wchar_t* contentType, bool googClient,
              const std::string& body, int& status, std::string& response) {
    status = 0;
    response.clear();
    HINTERNET session = WinHttpOpen(
        L"Monitor/" WB_VERSION_WSTRING, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) return false;
    if (!WinHttpSetTimeouts(session, 5000, 5000, 10000, 10000)) {
        WinHttpCloseHandle(session);
        return false;
    }
    HINTERNET connection = WinHttpConnect(session, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET req = connection
        ? WinHttpOpenRequest(
              connection, L"POST", path, nullptr,
              WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
        : nullptr;
    if (req) g_agActiveRequest.store(req, std::memory_order_release);  // abortable from StopAntigravitySampler
    DWORD redirect = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    bool configured = req && WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &redirect, sizeof(redirect));
    if (configured && !userAgent.empty()) {
        std::wstring ua = L"User-Agent: " + userAgent;
        configured = WinHttpAddRequestHeaders(req, ua.c_str(), static_cast<DWORD>(-1),
                                              WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE) != FALSE;
        ZeroWString(ua);
    }
    std::wstring headers;
    headers.reserve(bearer.size() + 128);
    if (!bearer.empty()) {
        headers += L"Authorization: Bearer ";
        headers += bearer;
        headers += L"\r\n";
    }
    headers += L"Content-Type: ";
    headers += contentType;
    headers += L"\r\nAccept: */*\r\n";
    if (googClient) headers += L"x-goog-api-client: gl-node/22.21.1\r\n";

    bool sent = configured &&
                !g_agStop.load(std::memory_order_acquire) &&
                WinHttpSendRequest(
                    req, headers.c_str(), static_cast<DWORD>(headers.size()),
                    const_cast<char*>(body.data()), static_cast<DWORD>(body.size()),
                    static_cast<DWORD>(body.size()), 0);
    ZeroWString(headers);

    bool received = false;
    std::string collected;
    if (sent && !g_agStop.load(std::memory_order_acquire) && WinHttpReceiveResponse(req, nullptr)) {
        DWORD code = 0;
        DWORD size = sizeof(code);
        WinHttpQueryHeaders(
            req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            nullptr, &code, &size, nullptr);
        status = static_cast<int>(code);
        char buffer[4096];
        DWORD bytes = 0;
        bool complete = false;
        while (!g_agStop.load(std::memory_order_acquire) && WinHttpReadData(req, buffer, sizeof(buffer), &bytes)) {
            if (bytes == 0) { complete = true; break; }
            collected.append(buffer, bytes);
            if (collected.size() > 64 * 1024) break;
        }
        SecureZeroMemory(buffer, sizeof(buffer));
        if (complete && status == 200) {
            response = collected;
            received = true;
        } else if (complete) {
            received = true;  // caller maps status; the error body is never kept or reported
        }
    }
    ZeroString(collected);
    // Only the side that exchanges req out of g_agActiveRequest closes it; Stop may already have.
    if (req && g_agActiveRequest.exchange(nullptr, std::memory_order_acq_rel) == req) WinHttpCloseHandle(req);
    if (connection) WinHttpCloseHandle(connection);
    WinHttpCloseHandle(session);
    return received;
}

bool PostJson(const wchar_t* host, const wchar_t* path, const std::wstring& userAgent,
              const std::wstring& bearer, const std::string& body,
              int& status, std::string& response) {
    return HttpPost(host, path, userAgent, bearer, L"application/json", true, body, status, response);
}

bool ExtractTopString(const std::string& json, const char* key, std::string& value) {
    const std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return false;
    pos++;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) pos++;
    if (pos >= json.size() || json[pos] != '"') return false;
    const size_t end = json.find('"', pos + 1);
    if (end == std::string::npos) return false;
    value.assign(json.data() + pos + 1, end - pos - 1);
    return !value.empty();
}

std::string JsonEscape(const std::string& value) {
    std::string out;
    for (char c : value) {
        if (c == '"' || c == '\\') out.push_back('\\');
        out.push_back(c);
    }
    return out;
}

}  // namespace

bool FetchAntigravityUsage(AiUsage& gemini, AiUsage& claudeGpt) {
    gemini = AiUsage{};
    claudeGpt = AiUsage{};

    std::string blob;
    if (!ReadKeyringBlob(blob)) {
        gemini.error = AiError::NoToken;
        claudeGpt.error = AiError::NoToken;
        return false;
    }
    std::string json;
    AntigravityCredential cred;
    const bool parsed = DecodeKeyringStorage(blob, json) && ParseKeyringCredential(json, cred);
    ZeroString(blob);
    ZeroString(json);
    if (!parsed || cred.accessToken.empty()) {
        ZeroCredential(cred);
        gemini.error = AiError::NoToken;
        claudeGpt.error = AiError::NoToken;
        return false;
    }

    auto fail = [&](AiError error) {
        ZeroCredential(cred);
        gemini = AiUsage{};
        gemini.error = error;
        claudeGpt = gemini;
        return false;
    };

    if (CredentialNeedsRefresh(cred, NowUnixMs()) && !cred.refreshToken.empty()) {
        const char* oauthClientId = std::getenv("GOOGLE_OAUTH_CLIENT_ID");
        const char* oauthClientSecret = std::getenv("GOOGLE_OAUTH_CLIENT_SECRET");
        if (!oauthClientId || !oauthClientSecret) return fail(AiError::NoToken);
        std::string encodedRefreshToken = UrlEncodeForm(cred.refreshToken);
        std::string form = "client_id=";
        form += oauthClientId;
        form += "&client_secret=";
        form += oauthClientSecret;
        form += "&refresh_token=";
        form += encodedRefreshToken;
        ZeroString(encodedRefreshToken);
        form += "&grant_type=refresh_token";
        int status = 0;
        std::string response;
        const bool received = HttpPost(
            L"oauth2.googleapis.com", L"/token", L"", L"",
            L"application/x-www-form-urlencoded", false, form, status, response);
        ZeroString(form);
        if (!received) return fail(AiError::Network);
        if (status == 400 || status == 401) return fail(AiError::Unauthorized);
        if (status != 200) return fail(AiError::Network);
        std::string fresh;
        const bool got = ExtractTopString(response, "access_token", fresh);
        ZeroString(response);
        if (!got) return fail(AiError::Parse);
        ZeroString(cred.accessToken);
        cred.accessToken = fresh;
        ZeroString(fresh);
    }

    std::wstring bearer(cred.accessToken.begin(), cred.accessToken.end());
    const wchar_t* host = L"daily-cloudcode-pa.googleapis.com";

    int status = 0;
    std::string response;
    bool received = PostJson(
        host, L"/v1internal:loadCodeAssist",
        L"antigravity/1.20.5 windows/amd64 google-api-nodejs-client/10.3.0",
        bearer,
        "{\"mode\":\"FULL_ELIGIBILITY_CHECK\",\"metadata\":{\"ideName\":\"antigravity\",\"ideType\":\"ANTIGRAVITY\",\"ideVersion\":\"1.20.5\",\"pluginVersion\":\"monitor\",\"platform\":\"WINDOWS_AMD64\",\"updateChannel\":\"stable\",\"pluginType\":\"GEMINI\"}}",
        status, response);
    if (!received) { ZeroWString(bearer); return fail(AiError::Network); }
    if (status != 200) { ZeroWString(bearer); return fail(ErrorForStatus(status)); }

    const std::string project = LoadCodeAssistProject(response);
    ZeroString(response);
    if (project.empty()) { ZeroWString(bearer); return fail(AiError::Parse); }

    const std::string projectBody = "{\"project\":\"" + JsonEscape(project) + "\"}";

    received = PostJson(
        host, L"/v1internal:fetchAvailableModels",
        L"antigravity/1.20.5 windows/amd64", bearer, projectBody, status, response);
    ZeroString(response);
    if (!received) { ZeroWString(bearer); return fail(AiError::Network); }
    if (status != 200) { ZeroWString(bearer); return fail(ErrorForStatus(status)); }

    received = PostJson(
        host, L"/v1internal:retrieveUserQuotaSummary",
        L"antigravity/cli/1.4.10 windows/amd64", bearer, projectBody, status, response);
    ZeroWString(bearer);
    if (!received) return fail(AiError::Network);
    if (status != 200) return fail(ErrorForStatus(status));

    const bool ok = ParseAntigravityQuota(response, gemini, claudeGpt);
    ZeroString(response);
    ZeroCredential(cred);
    return ok;
}

bool AntigravitySnapshot(AiUsage& gemini, AiUsage& claudeGpt) {
    AcquireSRWLockShared(&g_agLock);
    gemini = g_agCache;
    claudeGpt = g_agClaudeCache;
    ReleaseSRWLockShared(&g_agLock);
    return true;
}

void StartAntigravitySampler() {
    if (g_agThread) return;
    g_agStop.store(false, std::memory_order_release);
    if (!g_agWake) g_agWake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    g_agThread = CreateThread(nullptr, 0, AntigravityWorker, nullptr, 0, nullptr);
}

void StopAntigravitySampler() {
    g_agStop.store(true, std::memory_order_release);
    HINTERNET inflight = g_agActiveRequest.exchange(nullptr, std::memory_order_acq_rel);
    if (inflight) WinHttpCloseHandle(inflight);
    if (g_agWake) SetEvent(g_agWake);
    if (g_agThread) {
        WaitForSingleObject(g_agThread, INFINITE);
        CloseHandle(g_agThread);
        g_agThread = nullptr;
    }
    if (g_agWake) {
        CloseHandle(g_agWake);
        g_agWake = nullptr;
    }
}

}  // namespace metrics
