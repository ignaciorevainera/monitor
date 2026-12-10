#pragma once
// A small transparent strip on the taskbar, just left of the notification area, showing
// "[icon] 30%  [icon] 93%". Implemented as a layered child window of the taskbar (Shell_TrayWnd), with a
// copy on each secondary-monitor taskbar (Shell_SecondaryTrayWnd) next to its clock.
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>
#include "brands.h"
#include "devices.h"

struct WidgetItem {
    DeviceKind kind = DeviceKind::Other;
    int  percent  = -1;     // -1 = unknown
    std::wstring text;      // shown instead of the percentage when set (coarse levels like "Low")
    bool charging = false;
    bool full     = false;  // on power and fully charged: a green check mark instead of the bolt
    bool dim      = false;  // asleep / stale value
    bool low      = false;
    bool bluetooth = false;  // picks the Bluetooth icon when the device type is unknown
    std::wstring label;      // tiny caption on the icon; set only when two devices of one kind are shown
    Accent accent  = Accent::None;  // brand color for the icon, its glow and the level bar
    int metric     = -1;     // >= 0: system metric id
    wchar_t glyphOverride = 0;  // explicit Segoe Fluent glyph when non-zero
    std::wstring name;       // human-readable name for overflow tooltip
    int severity   = 0;
    std::wstring inlineTempText;
    int inlineTempSeverity = 0;
    std::wstring word;
    int labelStyle = 0;
    enum class Logo : uint8_t { None = 0, OpenCode, Antigravity, Claude };
    Logo logo = Logo::None;
};

namespace widget {
struct SeverityRgb {
    BYTE r, g, b;
};
inline constexpr SeverityRgb SeverityColor(int severity, bool light) {
    if (severity >= 2) return light ? SeverityRgb{ 196, 30, 40 } : SeverityRgb{ 255, 45, 45 };
    if (severity == 1) return light ? SeverityRgb{ 196, 90, 0 } : SeverityRgb{ 255, 135, 40 };
    return light ? SeverityRgb{ 0, 0, 0 } : SeverityRgb{ 255, 255, 255 };
}
// Creates the widget on the primary taskbar. Clicks are reported by posting `clickMsg` to `notifyWnd`.
bool Create(HINSTANCE inst, HWND notifyWnd, UINT clickMsg, bool lightTheme);
void Destroy();
bool Alive();
void SetItems(const std::vector<WidgetItem>& items, const std::wstring& tooltip);
void SetLightTheme(bool light);
void SuspendHover();
void SetTooltipActive(bool active);
// Draws a rounded plate in the taskbar's colours behind the text (kept across Create/Destroy).
void SetBackground(bool on);
// Icon above the percentage instead of beside it, when the taskbar is tall enough (kept across Create/Destroy).
void SetStacked(bool on);
// Which taskbars show the strip: L"all" (default), L"main", or the id of one other monitor from
// OtherMonitors() (then only that monitor shows it). Kept across Create/Destroy.
void SetMonitorChoice(const std::wstring& choice);
struct MonitorOption {
    std::wstring id;     // lasting monitor identity, stored in the settings
    std::wstring label;  // "Display 3 (right)"
};
// The monitors other than the main one that have a horizontal taskbar (empty with one monitor).
std::vector<MonitorOption> OtherMonitors();
// Re-checks the taskbar layout and moves the widget if needed; call about once a second.
// Returns false when the taskbar it was attached to is gone.
bool Reposition();
}
