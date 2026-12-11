#pragma once

#include <cstdint>
#include <string>

namespace metrics {

enum class AiError : uint8_t { None = 0, NoToken, Unauthorized, Forbidden, Network, RateLimited, Parse };

struct AiMeter {
    int percent = -1;
    bool limited = false;
    std::string resetsAt;
};

struct AiUsage {
    AiMeter meter[3];
    bool ok = false;
    AiError error = AiError::NoToken;
};

enum class AiDisplay : uint8_t { All = 0, Monthly = 1, FiveHour = 2, Weekly = 3 };

bool ParseAiUsage(const std::string& json, AiUsage& out);
std::wstring FormatAiUsage(const AiUsage& ai);  // all three periods
std::wstring FormatAiUsage(const AiUsage& ai, AiDisplay display);
int AiPercent(const AiUsage& ai, AiDisplay display);  // selected window, or worst present period for All
std::wstring FormatAiReset(const std::string& iso);
int AiSeverity(const AiUsage& ai);

}  // namespace metrics
