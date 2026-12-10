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

struct AntigravityUsage {
    int weeklyPercent = -1;
    std::string resetsAt;
    bool ok = false;
    AiError error = AiError::NoToken;
};

bool DecodeKeyringStorage(const std::string& raw, std::string& json);
bool ParseKeyringCredential(const std::string& json, AntigravityCredential& out);
bool ParseRfc3339UtcMs(const std::string& iso, long long& out);
bool CredentialNeedsRefresh(const AntigravityCredential& cred, long long nowUnixMs);
std::string UrlEncodeForm(const std::string& value);
std::string LoadCodeAssistProject(const std::string& json);
bool ParseQuotaSummary(const std::string& json, AntigravityUsage& out);
std::wstring FormatAntigravityUsage(const AntigravityUsage& usage);
int AntigravitySeverity(const AntigravityUsage& usage);

bool FetchAntigravityUsage(AntigravityUsage& out);
bool AntigravitySnapshot(AntigravityUsage& out);
void StartAntigravitySampler();
void StopAntigravitySampler();

}  // namespace metrics
