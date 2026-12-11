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
    assert(ParseRfc3339UtcMs("2026-12-09T23:42:33.246+05:30", ms));
    assert(ms == 1796839953246LL);

    assert(UrlEncodeForm("1//0ab-_.") == "1%2F%2F0ab-_.");

    assert(LoadCodeAssistProject(R"({"cloudaicompanionProject":"proj-bare"})") == "proj-bare");
    assert(LoadCodeAssistProject(R"({"cloudaicompanionProject":{"id":"proj-id"}})") == "proj-id");
    assert(LoadCodeAssistProject(R"({"cloudaicompanionProject":{"projectId":"proj-field"}})") == "proj-field");
    assert(LoadCodeAssistProject(R"({})").empty());

    const std::string quota = R"({"response":{"groups":[
     {"displayName":"Gemini Models","buckets":[
       {"bucketId":"gemini-weekly","window":"weekly","remainingFraction":0.68780273,"resetTime":"2026-12-13T20:23:23Z"},
       {"bucketId":"gemini-5h","window":"5h","remainingFraction":0.90702885,"resetTime":"2026-12-10T20:39:44Z"}]},
     {"displayName":"Claude and GPT models","buckets":[
       {"bucketId":"3p-weekly","window":"weekly","remainingFraction":1},
       {"bucketId":"3p-5h","window":"5h","remainingFraction":1}]}]}})";
    AiUsage gem;
    AiUsage cl;
    assert(ParseAntigravityQuota(quota, gem, cl));
    assert(gem.ok && cl.ok);
    assert(gem.meter[0].percent == 9);
    assert(gem.meter[1].percent == 31);
    assert(gem.meter[2].percent == -1);
    assert(gem.meter[0].resetsAt == "2026-12-10T20:39:44Z");
    assert(gem.meter[1].resetsAt == "2026-12-13T20:23:23Z");
    assert(cl.meter[0].percent == 0);
    assert(cl.meter[1].percent == 0);
    assert(cl.meter[0].resetsAt.empty());

    AiUsage g2, c2;
    assert(ParseAntigravityQuota(
        R"({"groups":[{"displayName":"Gemini Models","buckets":[{"bucketId":"gemini-weekly","window":"weekly","remainingFraction":0.5}]}]}})",
        g2, c2));
    assert(g2.ok);
    assert(g2.meter[1].percent == 50);
    assert(g2.meter[0].percent == -1);
    assert(!c2.ok && c2.error == AiError::Parse);

    AiUsage g3, c3;
    assert(ParseAntigravityQuota(
        R"({"groups":[{"displayName":"Gemini Models","buckets":[
          {"bucketId":"renamed-5h","window":"5h","remainingFraction":0.25},
          {"bucketId":"renamed-wk","window":"weekly","disabled":true}]}]}})",
        g3, c3));
    assert(g3.meter[0].percent == 75);
    assert(g3.meter[1].percent == 100);

    AiUsage g4, c4;
    assert(ParseAntigravityQuota(
        R"({"groups":[{"displayName":"Claude and GPT models","buckets":[{"bucketId":"3p-weekly","window":"weekly","remainingFraction":0.3}]}]}})",
        g4, c4));
    assert(!g4.ok);
    assert(c4.ok && c4.meter[1].percent == 70);

    AiUsage g5, c5;
    assert(ParseAntigravityQuota(
        R"({"groups":[{"displayName":"Gemini Models","buckets":[{"bucketId":"gemini-weekly","window":"weekly","remainingFraction":1e999}]}]}})",
        g5, c5));
    assert(g5.ok && g5.meter[1].percent == 100);
    std::puts("antigravity_usage_test: all passed");
    return 0;
}
