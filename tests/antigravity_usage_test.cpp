// tests/antigravity_usage_test.cpp
#include "../src/metrics/antigravity_usage.h"

#include <cassert>
#include <cstdio>
#include <string>

using namespace metrics;

int main() {
    const std::string keyring =
        R"({"token":{"access_token":"at","refresh_token":"rt","expiry":"2026-12-09T18:12:33.2460101Z"},"id_token_email":"a@b.c","writer_id":"x"})";
    AntigravityCredential cred;
    assert(ParseKeyringCredential(keyring, cred));
    assert(cred.accessToken == "at");
    assert(cred.refreshToken == "rt");
    assert(cred.expiryUnixMs == 1796839953246LL);
    assert(!ParseKeyringCredential(R"({"id_token_email":"a@b.c"})", cred));

    std::string decoded;
    assert(DecodeKeyringStorage("go-keyring-base64:e30=", decoded));
    assert(decoded == "{}");
    assert(!DecodeKeyringStorage("go-keyring-base64:@@@", decoded));
    assert(DecodeKeyringStorage("{\"a\":1}", decoded));
    assert(decoded == "{\"a\":1}");

    assert(CredentialNeedsRefresh({ "at", "rt", 1000 }, 5000));
    assert(!CredentialNeedsRefresh({ "at", "rt", 5 * 60000 }, 0));
    assert(!CredentialNeedsRefresh({ "at", "rt", 0 }, 9000000000000LL));

    long long ms = 0;
    assert(ParseRfc3339UtcMs("2026-12-09T18:12:33.2460101Z", ms));
    assert(ms == 1796839953246LL);
    assert(ParseRfc3339UtcMs("2026-12-09T15:12:33.2460101-03:00", ms));
    assert(ms == 1796839953246LL);
    assert(!ParseRfc3339UtcMs("2026-12-09 18:12:33", ms));

    assert(UrlEncodeForm("1//0ab-_.") == "1%2F%2F0ab-_.");

    assert(LoadCodeAssistProject(R"({"cloudaicompanionProject":"proj-bare"})") == "proj-bare");
    assert(LoadCodeAssistProject(R"({"cloudaicompanionProject":{"id":"proj-id"}})") == "proj-id");
    assert(LoadCodeAssistProject(R"({"cloudaicompanionProject":{"projectId":"proj-field"}})") == "proj-field");
    assert(LoadCodeAssistProject(R"({})").empty());

    const std::string quota =
        R"({"response":{"groups":[{"displayName":"Gemini Models","buckets":[{"bucketId":"gemini-weekly","window":"weekly","remainingFraction":0.71854556,"resetTime":"2026-12-13T20:23:23Z"}]},{"displayName":"Claude and GPT models","buckets":[{"bucketId":"3p-weekly","window":"weekly","remainingFraction":1}]}]}})";
    AntigravityUsage u;
    assert(ParseQuotaSummary(quota, u));
    assert(u.ok && u.weeklyPercent == 28);
    assert(u.resetsAt == "2026-12-13T20:23:23Z");
    assert(FormatAntigravityUsage(u) == L"28%");

    AntigravityUsage zero;
    assert(ParseQuotaSummary(
        R"({"groups":[{"displayName":"Gemini Models","buckets":[{"bucketId":"gemini-weekly","window":"weekly"}]}]})",
        zero));
    assert(zero.weeklyPercent == 100);

    AntigravityUsage renamed;
    assert(ParseQuotaSummary(
        R"({"groups":[{"displayName":"Gemini Models","buckets":[{"bucketId":"a-new-id","window":"weekly","remainingFraction":0.5}]}]})",
        renamed));
    assert(renamed.weeklyPercent == 50);

    AntigravityUsage third;
    assert(!ParseQuotaSummary(
        R"({"groups":[{"displayName":"Claude and GPT models","buckets":[{"bucketId":"3p-weekly","window":"weekly","remainingFraction":0.3}]}]})",
        third));
    assert(third.error == AiError::Parse);

    AntigravityUsage off;
    assert(ParseQuotaSummary(
        R"({"groups":[{"displayName":"Gemini Models","buckets":[{"bucketId":"gemini-weekly","window":"weekly","remainingFraction":1,"disabled":true}]}]})",
        off));
    assert(off.weeklyPercent == 100);

    AntigravityUsage s;
    s.ok = true;
    s.weeklyPercent = 79;
    assert(AntigravitySeverity(s) == 0);
    s.weeklyPercent = 80;
    assert(AntigravitySeverity(s) == 1);
    s.weeklyPercent = 100;
    assert(AntigravitySeverity(s) == 2);
    s.ok = false;
    assert(AntigravitySeverity(s) == 0);
    assert(FormatAntigravityUsage(AntigravityUsage{}) == L"--");
    assert(FormatAntigravityUsage(s) == L"--");
    AntigravityUsage fresh;
    fresh.ok = true;
    fresh.weeklyPercent = 0;
    assert(FormatAntigravityUsage(fresh) == L"0%");

    std::puts("antigravity_usage_test: all passed");
    return 0;
}
