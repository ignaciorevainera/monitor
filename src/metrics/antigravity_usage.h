#pragma once

#include <cstdint>
#include <string>

#include "ai_usage.h"

namespace metrics {

struct AntigravityCredential {
    std::string accessToken;
    std::string refreshToken;
    long long expiryUnixMs = 0;
};

bool DecodeKeyringStorage(const std::string& raw, std::string& json);
bool ParseKeyringCredential(const std::string& json, AntigravityCredential& out);
bool ParseRfc3339UtcMs(const std::string& iso, long long& out);
bool CredentialNeedsRefresh(const AntigravityCredential& cred, long long nowUnixMs);
std::string UrlEncodeForm(const std::string& value);
std::string LoadCodeAssistProject(const std::string& json);
bool ParseAntigravityQuota(const std::string& json, AiUsage& gemini, AiUsage& claudeGpt);

bool FetchAntigravityUsage(AiUsage& gemini, AiUsage& claudeGpt);
bool AntigravitySnapshot(AiUsage& gemini, AiUsage& claudeGpt);
void StartAntigravitySampler();
void StopAntigravitySampler();

}  // namespace metrics
