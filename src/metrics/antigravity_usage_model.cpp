#include "antigravity_usage.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace metrics {

namespace {

bool IsWs(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

// Same string-aware key scan as ai_usage.cpp.
bool FindKeyColon(const std::string& s, const char* key, size_t& valPos) {
    const size_t keyLen = std::strlen(key);
    bool inString = false;
    bool escape = false;
    for (size_t i = 0; i < s.size(); i++) {
        const char c = s[i];
        if (inString) {
            if (escape) {
                escape = false;
            } else if (c == '\\') {
                escape = true;
            } else if (c == '"') {
                inString = false;
            }
            continue;
        }
        if (c == '"') {
            if (i + keyLen <= s.size() && s.compare(i, keyLen, key) == 0) {
                size_t p = i + keyLen;
                while (p < s.size() && IsWs(s[p])) p++;
                if (p < s.size() && s[p] == ':') {
                    p++;
                    while (p < s.size() && IsWs(s[p])) p++;
                    if (p < s.size()) {
                        valPos = p;
                        return true;
                    }
                }
            }
            inString = true;
        }
    }
    return false;
}

bool ExtractString(const std::string& obj, const char* key, std::string& out) {
    size_t pos = 0;
    if (!FindKeyColon(obj, key, pos)) return false;
    if (obj[pos] != '"') return false;

    std::string res;
    bool escape = false;
    for (size_t i = pos + 1; i < obj.size(); i++) {
        const char c = obj[i];
        if (escape) {
            res.push_back(c);
            escape = false;
        } else if (c == '\\') {
            escape = true;
        } else if (c == '"') {
            out = res;
            return true;
        } else {
            res.push_back(c);
        }
    }
    return false;
}

// Extract a balanced {...} object starting at pos (pos points at '{').
bool ExtractObjectAt(const std::string& s, size_t pos, std::string& obj) {
    if (pos >= s.size() || s[pos] != '{') return false;
    int depth = 0;
    bool inString = false;
    bool escape = false;
    for (size_t i = pos; i < s.size(); i++) {
        const char c = s[i];
        if (inString) {
            if (escape) {
                escape = false;
            } else if (c == '\\') {
                escape = true;
            } else if (c == '"') {
                inString = false;
            }
            continue;
        }
        if (c == '"') {
            inString = true;
        } else if (c == '{') {
            depth++;
        } else if (c == '}') {
            depth--;
            if (depth == 0) {
                obj = s.substr(pos, i - pos + 1);
                return true;
            }
        }
    }
    return false;
}

bool ExtractObject(const std::string& obj, const char* key, std::string& out) {
    size_t pos = 0;
    if (!FindKeyColon(obj, key, pos)) return false;
    return ExtractObjectAt(obj, pos, out);
}

// Collect the top-level {...} elements of the array stored under key.
bool ExtractArrayObjects(const std::string& obj, const char* key, std::vector<std::string>& out) {
    size_t pos = 0;
    if (!FindKeyColon(obj, key, pos)) return false;
    if (pos >= obj.size() || obj[pos] != '[') return false;

    out.clear();
    bool inString = false;
    bool escape = false;
    size_t i = pos + 1;
    while (i < obj.size()) {
        const char c = obj[i];
        if (inString) {
            if (escape) {
                escape = false;
            } else if (c == '\\') {
                escape = true;
            } else if (c == '"') {
                inString = false;
            }
            i++;
            continue;
        }
        if (c == '"') {
            inString = true;
            i++;
        } else if (c == '{') {
            std::string elem;
            if (!ExtractObjectAt(obj, i, elem)) return false;
            out.push_back(elem);
            i += elem.size();
        } else if (c == ']') {
            return true;
        } else {
            i++;
        }
    }
    return false;
}

bool ExtractDouble(const std::string& obj, const char* key, double& out) {
    size_t pos = 0;
    if (!FindKeyColon(obj, key, pos)) return false;
    const char* begin = obj.c_str() + pos;
    char* end = nullptr;
    const double v = std::strtod(begin, &end);
    if (end == begin) return false;
    out = v;
    return true;
}

bool ExtractBool(const std::string& obj, const char* key, bool& out) {
    size_t pos = 0;
    if (!FindKeyColon(obj, key, pos)) return false;
    if (obj.compare(pos, 4, "true") == 0) {
        out = true;
        return true;
    }
    if (obj.compare(pos, 5, "false") == 0) {
        out = false;
        return true;
    }
    return false;
}

std::string ToLower(const std::string& s) {
    std::string r = s;
    for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}

bool ContainsCi(const std::string& haystack, const char* needleLower) {
    return ToLower(haystack).find(needleLower) != std::string::npos;
}

bool EndsWith(const std::string& s, const char* suffix) {
    const size_t n = std::strlen(suffix);
    return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

std::string Trim(const std::string& s) {
    size_t b = 0;
    size_t e = s.size();
    while (b < e && IsWs(s[b])) b++;
    while (e > b && IsWs(s[e - 1])) e--;
    return s.substr(b, e - b);
}

int Base64Val(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

bool Base64Decode(const std::string& in, std::string& out) {
    if (in.size() % 4 == 1) return false;
    size_t pad = 0;
    for (size_t i = 0; i < in.size(); i++) {
        const char c = in[i];
        if (c == '=') {
            pad++;
            if (pad > 2) return false;
        } else {
            if (pad > 0) return false;  // data after padding
            if (Base64Val(c) < 0) return false;
        }
    }
    if (pad > 0 && in.size() % 4 != 0) return false;

    out.clear();
    auto valAt = [&](size_t i) -> int {
        return (i < in.size() && in[i] != '=') ? Base64Val(in[i]) : 0;
    };
    size_t i = 0;
    while (i < in.size()) {
        const size_t rem = in.size() - i;
        if (rem >= 4) {
            const int a = valAt(i), b = valAt(i + 1), c = valAt(i + 2), d = valAt(i + 3);
            if (in[i + 2] == '=') {
                out.push_back(static_cast<char>((a << 2) | (b >> 4)));
            } else if (in[i + 3] == '=') {
                out.push_back(static_cast<char>((a << 2) | (b >> 4)));
                out.push_back(static_cast<char>(((b & 0xF) << 4) | (c >> 2)));
            } else {
                out.push_back(static_cast<char>((a << 2) | (b >> 4)));
                out.push_back(static_cast<char>(((b & 0xF) << 4) | (c >> 2)));
                out.push_back(static_cast<char>(((c & 0x3) << 6) | d));
            }
            i += 4;
        } else if (rem == 3) {
            const int a = valAt(i), b = valAt(i + 1), c = valAt(i + 2);
            out.push_back(static_cast<char>((a << 2) | (b >> 4)));
            out.push_back(static_cast<char>(((b & 0xF) << 4) | (c >> 2)));
            i += 3;
        } else if (rem == 2) {
            const int a = valAt(i), b = valAt(i + 1);
            out.push_back(static_cast<char>((a << 2) | (b >> 4)));
            i += 2;
        } else {
            return false;  // rem == 1, already excluded above
        }
    }
    return true;
}

int DaysFromCivil(int y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<int>(doe) - 719468;
}

bool IsLeap(int y) {
    return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

}  // namespace

bool DecodeKeyringStorage(const std::string& raw, std::string& json) {
    const char* prefix = "go-keyring-base64:";
    const size_t prefixLen = std::strlen(prefix);
    if (raw.compare(0, prefixLen, prefix) != 0) {
        json = raw;
        return true;
    }
    std::string decoded;
    if (!Base64Decode(raw.substr(prefixLen), decoded)) return false;
    json = decoded;
    return true;
}

// shortcut: std::string copies inside the model are not wiped; the Windows layer wipes blob/JSON, revisit if the model gains other secret inputs.
bool ParseKeyringCredential(const std::string& json, AntigravityCredential& out) {
    std::string token;
    if (!ExtractObject(json, "\"token\"", token)) return false;

    AntigravityCredential parsed;
    if (!ExtractString(token, "\"access_token\"", parsed.accessToken) || parsed.accessToken.empty()) {
        return false;
    }
    ExtractString(token, "\"refresh_token\"", parsed.refreshToken);
    std::string expiry;
    if (ExtractString(token, "\"expiry\"", expiry)) {
        ParseRfc3339UtcMs(expiry, parsed.expiryUnixMs);
    }
    out = parsed;
    return true;
}

bool ParseRfc3339UtcMs(const std::string& iso, long long& out) {
    // YYYY-MM-DDTHH:MM:SS[.frac](Z | +HH:MM | -HH:MM), frac 1-7 digits, only first 3 used (ms).
    const size_t n = iso.size();
    if (n < 20) return false;
    long long offsetMinutes = 0;
    size_t coreEnd = 0;  // index just past the seconds/fraction core
    if (iso[n - 1] == 'Z') {
        coreEnd = n - 1;
    } else if (n >= 25 && iso[n - 3] == ':' && (iso[n - 6] == '+' || iso[n - 6] == '-')) {
        const size_t digitPos[] = { n - 5, n - 4, n - 2, n - 1 };
        for (int p2 : digitPos) {
            if (!std::isdigit(static_cast<unsigned char>(iso[p2]))) return false;
        }
        const int oh = (iso[n - 5] - '0') * 10 + (iso[n - 4] - '0');
        const int om = (iso[n - 2] - '0') * 10 + (iso[n - 1] - '0');
        if (oh > 23 || om > 59) return false;
        offsetMinutes = (iso[n - 6] == '-') ? -(oh * 60 + om) : (oh * 60 + om);
        coreEnd = n - 6;
    } else {
        return false;
    }
    if (iso[4] != '-' || iso[7] != '-' || iso[10] != 'T' || iso[13] != ':' || iso[16] != ':') return false;
    const int digitPos[] = { 0, 1, 2, 3, 5, 6, 8, 9, 11, 12, 14, 15, 17, 18 };
    for (int p : digitPos) {
        if (!std::isdigit(static_cast<unsigned char>(iso[p]))) return false;
    }

    int msPart = 0;
    if (coreEnd == 19) {
        // no fraction
    } else if (iso[19] == '.') {
        const size_t fracLen = coreEnd - 20;  // between '.' at 19 and the zone suffix
        if (fracLen < 1 || fracLen > 7) return false;
        for (size_t i = 20; i < coreEnd; i++) {
            if (!std::isdigit(static_cast<unsigned char>(iso[i]))) return false;
        }
        const size_t take = std::min<size_t>(fracLen, 3);
        for (size_t i = 0; i < take; i++) msPart = msPart * 10 + (iso[20 + i] - '0');
        for (size_t i = take; i < 3; i++) msPart *= 10;
    } else {
        return false;
    }

    auto num = [&](size_t pos, size_t len) {
        int v = 0;
        for (size_t i = 0; i < len; i++) v = v * 10 + (iso[pos + i] - '0');
        return v;
    };
    const int year = num(0, 4);
    const int month = num(5, 2);
    const int day = num(8, 2);
    const int hour = num(11, 2);
    const int minute = num(14, 2);
    const int second = num(17, 2);

    if (month < 1 || month > 12) return false;
    static const int kDays[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    const int maxDay = kDays[month - 1] + (month == 2 && IsLeap(year) ? 1 : 0);
    if (day < 1 || day > maxDay) return false;
    if (hour > 23 || minute > 59 || second > 59) return false;

    const long long days = DaysFromCivil(year, static_cast<unsigned>(month), static_cast<unsigned>(day));
    out = (((days * 24 + hour) * 60 + minute) * 60 + second) * 1000LL + msPart - offsetMinutes * 60000LL;
    return true;
}

bool CredentialNeedsRefresh(const AntigravityCredential& cred, long long nowUnixMs) {
    return cred.expiryUnixMs != 0 && cred.expiryUnixMs <= nowUnixMs + 60000;
}

std::string UrlEncodeForm(const std::string& value) {
    static const char* kHex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : value) {
        const bool unreserved = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                                (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~';
        if (unreserved) {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(kHex[(c >> 4) & 0xF]);
            out.push_back(kHex[c & 0xF]);
        }
    }
    return out;
}

std::string LoadCodeAssistProject(const std::string& json) {
    size_t pos = 0;
    if (!FindKeyColon(json, "\"cloudaicompanionProject\"", pos)) return "";
    if (pos >= json.size()) return "";
    if (json[pos] == '"') {
        std::string v;
        ExtractString(json, "\"cloudaicompanionProject\"", v);
        return Trim(v);
    }
    if (json[pos] == '{') {
        std::string obj;
        if (!ExtractObjectAt(json, pos, obj)) return "";
        std::string v;
        if (ExtractString(obj, "\"id\"", v)) return Trim(v);
        if (ExtractString(obj, "\"projectId\"", v)) return Trim(v);
    }
    return "";
}

bool ParseAntigravityQuota(const std::string& json, AiUsage& gemini, AiUsage& claudeGpt) {
    gemini = AiUsage{};
    gemini.error = AiError::Parse;
    gemini.meter[2].percent = -1;
    claudeGpt = AiUsage{};
    claudeGpt.error = AiError::Parse;
    claudeGpt.meter[2].percent = -1;

    std::vector<std::string> groups;
    if (!ExtractArrayObjects(json, "\"groups\"", groups)) {
        std::string response;
        if (!ExtractObject(json, "\"response\"", response) ||
            !ExtractArrayObjects(response, "\"groups\"", groups)) {
            return false;
        }
    }

    bool gemFound = false;
    bool clFound = false;
    bool filledGem[2] = { false, false };
    bool filledCl[2] = { false, false };

    for (const std::string& group : groups) {
        std::string displayName;
        ExtractString(group, "\"displayName\"", displayName);
        const bool claudeByName = ContainsCi(displayName, "claude") || ContainsCi(displayName, "gpt");
        const bool geminiByName = ContainsCi(displayName, "gemini");

        std::vector<std::string> buckets;
        if (!ExtractArrayObjects(group, "\"buckets\"", buckets)) continue;

        for (const std::string& bucket : buckets) {
            std::string bucketId;
            std::string window;
            ExtractString(bucket, "\"bucketId\"", bucketId);
            ExtractString(bucket, "\"window\"", window);

            const bool fiveHour = (window == "5h") || EndsWith(bucketId, "-5h");
            const bool weekly = (window == "weekly") || EndsWith(bucketId, "-weekly");
            if (!fiveHour && !weekly) continue;

            AiUsage* target = nullptr;
            bool* found = nullptr;
            if (claudeByName) {
                target = &claudeGpt;
                found = &clFound;
            } else if (geminiByName) {
                target = &gemini;
                found = &gemFound;
            } else if (ContainsCi(bucketId, "3p")) {
                target = &claudeGpt;
                found = &clFound;
            } else if (ContainsCi(bucketId, "gemini")) {
                target = &gemini;
                found = &gemFound;
            } else {
                continue;
            }

            double frac = 0.0;
            const bool hasFrac = ExtractDouble(bucket, "\"remainingFraction\"", frac);
            bool disabled = false;
            ExtractBool(bucket, "\"disabled\"", disabled);

            int pct = 100;
            if (!disabled && hasFrac && std::isfinite(frac)) {
                pct = static_cast<int>(std::lround((1.0 - frac) * 100.0));
                pct = std::max(0, std::min(100, pct));
            }

            std::string resetTime;
            ExtractString(bucket, "\"resetTime\"", resetTime);

            const int wi = fiveHour ? 0 : 1;
            bool& filled = (target == &gemini ? filledGem[wi] : filledCl[wi]);
            if (filled) continue;  // duplicate bucket for same window: first wins
            filled = true;
            AiMeter& meter = target->meter[wi];
            meter.percent = pct;
            meter.resetsAt = resetTime;
            *found = true;
        }
    }

    if (gemFound) {
        gemini.ok = true;
        gemini.error = AiError::None;
    }
    if (clFound) {
        claudeGpt.ok = true;
        claudeGpt.error = AiError::None;
    }
    return gemini.ok || claudeGpt.ok;
}
}  // namespace metrics
