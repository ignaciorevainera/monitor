#include "../src/metrics/ai_usage.h"

#include <cassert>
#include <cstdio>

int main() {
    using namespace metrics;

    const std::string ok =
        R"({"usage":{"rolling":{"status":"ok","percent":30,"resetsAt":"2026-11-21T15:00:00.000Z"},)"
        R"("weekly":{"status":"rate-limited","percent":100,"resetsAt":"2026-11-23T00:00:00.000Z"},)"
        R"("monthly":{"status":"ok","percent":50,"resetsAt":"2026-12-01T00:00:00.000Z"}}})";

    AiUsage a{};
    assert(ParseAiUsage(ok, a));
    assert(a.ok);
    assert(a.error == AiError::None);
    assert(a.meter[0].percent == 30 && !a.meter[0].limited);
    assert(a.meter[1].percent == 100 && a.meter[1].limited);
    assert(a.meter[2].percent == 50 && !a.meter[2].limited);
    assert(FormatAiUsage(a) == L"30/100/50");
    assert(FormatAiUsage(a, AiDisplay::All) == L"30/100/50");
    assert(FormatAiUsage(a, AiDisplay::Monthly) == L"50%");
    assert(AiPercent(a, AiDisplay::All) == 100);
    assert(AiPercent(a, AiDisplay::Monthly) == 50);
    assert(AiSeverity(a) == 2);

    AiUsage warn = a;
    warn.meter[1] = { 80, false, "" };
    warn.meter[2] = { 20, false, "" };
    assert(AiSeverity(warn) == 1);

    AiUsage normal = a;
    normal.meter[0] = { 10, false, "" };
    normal.meter[1] = { 20, false, "" };
    normal.meter[2] = { 30, false, "" };
    assert(AiSeverity(normal) == 0);

    AiUsage bad{};
    assert(!ParseAiUsage("{}", bad));
    assert(bad.error == AiError::Parse);
    assert(!bad.ok);
    assert(FormatAiUsage(bad) == L"--");
    assert(FormatAiUsage(bad, AiDisplay::Monthly) == L"--");
    assert(AiPercent(bad, AiDisplay::All) == -1);
    assert(AiPercent(bad, AiDisplay::Monthly) == -1);
    assert(AiSeverity(bad) == 0);

    assert(FormatAiReset("2026-11-21T15:00:00.000Z") == L"2026-11-21 15:00 UTC");
    assert(FormatAiReset("") == L"");
    assert(FormatAiReset("basura") == L"");
    assert(FormatAiReset("2026-11-21T15:00:00+00:00") == L"");  // only a trailing-Z ISO is accepted

    const std::string withNull =
        R"({"usage":{"rolling":null,)"
        R"("weekly":{"status":"ok","percent":10,"resetsAt":"2026-11-23T00:00:00.000Z"},)"
        R"("monthly":{"status":"ok","percent":20,"resetsAt":"2026-12-01T00:00:00.000Z"}}})";
    AiUsage nulled{};
    assert(!ParseAiUsage(withNull, nulled));
    assert(nulled.error == AiError::Parse);

    const std::string overPercent =
        R"({"usage":{"rolling":{"status":"ok","percent":101,"resetsAt":""},)"
        R"("weekly":{"status":"ok","percent":10,"resetsAt":""},)"
        R"("monthly":{"status":"ok","percent":20,"resetsAt":""}}})";
    AiUsage over{};
    assert(!ParseAiUsage(overPercent, over));

    AiUsage limited{};
    limited.ok = true;
    limited.meter[1] = { 10, true, "" };  // rate-limited below every threshold still reads critical
    assert(AiSeverity(limited) == 2);

    static_assert(static_cast<uint8_t>(AiDisplay::All) == 0, "persisted value");
    static_assert(static_cast<uint8_t>(AiDisplay::Monthly) == 1, "legacy MonthlyOnly");
    static_assert(static_cast<uint8_t>(AiDisplay::FiveHour) == 2, "new 5h");
    static_assert(static_cast<uint8_t>(AiDisplay::Weekly) == 3, "new weekly");

    AiUsage two{};
    two.ok = true;
    two.meter[0] = { 20, false, "" };
    two.meter[1] = { 40, false, "" };
    two.meter[2].percent = -1;
    assert(FormatAiUsage(two, AiDisplay::All) == L"20/40");
    assert(FormatAiUsage(two, AiDisplay::FiveHour) == L"20%");
    assert(FormatAiUsage(two, AiDisplay::Weekly) == L"40%");
    assert(FormatAiUsage(two, AiDisplay::Monthly) == L"--");
    assert(AiPercent(two, AiDisplay::All) == 40);
    assert(AiPercent(two, AiDisplay::FiveHour) == 20);
    assert(AiPercent(two, AiDisplay::Weekly) == 40);
    assert(AiPercent(two, AiDisplay::Monthly) == -1);
    assert(AiSeverity(two) == 0);

    AiUsage exhausted{};
    exhausted.ok = true;
    exhausted.meter[0] = { 100, true, "" };
    exhausted.meter[1].percent = -1;
    exhausted.meter[2].percent = -1;
    assert(AiSeverity(exhausted) == 2);

    AiUsage none{};
    none.ok = true;
    assert(FormatAiUsage(none, AiDisplay::All) == L"--");
    assert(AiPercent(none, AiDisplay::All) == -1);
    assert(FormatAiUsage(none, AiDisplay::FiveHour) == L"--");
    assert(AiPercent(none, AiDisplay::Weekly) == -1);

    std::puts("ai_usage_test: all passed");
    return 0;
}
