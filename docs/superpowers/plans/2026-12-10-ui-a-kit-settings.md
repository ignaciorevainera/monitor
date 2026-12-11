# UI propia A — Kit y ventana de configuración — Plan de implementación

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Construir el kit visual propio (tema, canvas, filas) y la ventana de configuración que centraliza todas las opciones, guardando por sección al pulsar Guardar y reemplazando la configuración del menú nativo.

**Architecture:** `src/ui/` con theme/canvas/rows puros y testeables, más `settings_window` que dibuja secciones y llama a un `SettingsHost` implementado en `main.cpp`. La UI nunca toca el registro directamente.

**Tech Stack:** C++17, Win32, GDI con doble buffer, MinGW-w64, `make`.

**Spec:** `docs/superpowers/specs/2026-12-10-ui-redesign-design.md`

## Global Constraints

- C++17, Win32, GDI; cero dependencias nuevas.
- DPI por monitor (`GetDpiForWindow`); tema claro/oscuro por `AppsUseLightTheme`.
- Colores exactos del spec: oscuro `#1B1B1F/#202024/#26262B/#34343A/#F2F2F3/#9A9AA2/#303036/#E5484D` (sin acento fijo); claro `#F4F5F7/#FFFFFF/#FFFFFF/#E1E3E8/#1B1B1F/#6B6F76/#ECEEF2/#C62F35`.
- Guardado por sección con borrador en la ventana: nada persiste ni se refleja en la franja hasta pulsar Guardar; Descartar revierte la sección.
- Acento (AccentChoice DWORD, default Rosa si falta): presets Rosa/Azul/Violeta/Verde/Naranja/Rojo + Sistema (DwmGetColorizationColor dinámico, fallback Rosa). Nunca hex fijo de acento en el código de UI.
- Clic izquierdo sobre el widget sigue abriendo el Administrador de tareas.
- No tocar `src/linux/`.
- Textos con `T()`/`TF()`; claves nuevas en `lang/es.txt` y `lang/_template.txt`.

## Review Focus

1. Ninguna opción que hoy vive en el menú queda inaccesible o cambia de valor de registro. Verificación manual por sección en Task 7.
2. Las acciones de dispositivo usan la clave del dispositivo, no un índice que pueda desplazarse. Test de modelo en Task 6 y verificación con `--demo`.
3. A 150 %/200 % DPI no hay texto cortado ni filas superpuestas. `ui::ScalePx` testeado en Task 1; verificación visual en Task 7.
4. Abrir la ventana dos veces reusa la instancia; cerrarla no cierra la app. Verificación en Task 3.
5. Si la ventana falla al crearse, el menú, el widget y el sampler siguen funcionando. Verificación en Task 3.

---

### Task 1: Tema y canvas

**Files:**
- Create: `src/ui/theme.h`, `src/ui/theme.cpp`
- Create: `src/ui/canvas.h`, `src/ui/canvas.cpp`
- Create: `src/ui/window.h`, `src/ui/window.cpp`
- Create: `tests/ui_theme_test.cpp`
- Modify: `Makefile` (target `test-ui-theme`, `test:`, `.PHONY`)

**Interfaces:**
- Produces: `ui::Rgb { uint8_t r,g,b; }`
- Produces: `ui::Theme { bool light; Rgb bg, sidebar, card, border, text, muted, hover, accent, accentText, danger; }`
- Produces: `ui::Theme ThemeFor(bool light, int accentChoice); constantes AccentPink=0, AccentBlue=1, AccentViolet=2, AccentGreen=3, AccentOrange=4, AccentRed=5, AccentSystem=6`
- Produces: `int ScalePx(int logical, int dpi);` (redondeo a entero, mínimo 1)
- Produces: `enum class FontRole { Title, Section, Body, Caption };` y `HFONT UiFont(FontRole role, int dpi);` (cacheado)
- Produces: `void ApplyWindowCorners(HWND, int radius);` y `void EnableDarkTitleBar(HWND, bool dark);`
- Produces: `ui::Canvas` con `Begin(HDC, int w, int h)`, `End()`, `dc()`, `Fill(RECT, Rgb)`, `RoundRect(RECT, int radius, Rgb fill, Rgb border)`, `Text(RECT, const std::wstring&, HFONT, Rgb, UINT flags)`, `Glyph(RECT, wchar_t, HFONT, Rgb)`, `Line(int,int,int,int,Rgb)`.

- [ ] **Step 1: Test que falla**

```cpp
// tests/ui_theme_test.cpp
#include "../src/ui/theme.h"
#include <cassert>
#include <cstdio>

int main() {
    const ui::Theme dark = ui::ThemeFor(false, ui::AccentPink);
    assert(!dark.light);
    assert(dark.bg.r == 0x1B && dark.bg.g == 0x1B && dark.bg.b == 0x1F);
    assert(dark.accent.r == 0xE9 && dark.accent.g == 0x1E && dark.accent.b == 0x63);
    const ui::Theme light = ui::ThemeFor(true, ui::AccentPink);
    assert(light.light);
    assert(light.bg.r == 0xF4 && light.bg.g == 0xF5 && light.bg.b == 0xF7);
    assert(light.accent.r == 0xC2 && light.accent.g == 0x18 && light.accent.b == 0x5B);
    assert(ui::ThemeFor(false, ui::AccentBlue).accent.r == 0x4F);
    assert(ui::ThemeFor(false, ui::AccentSystem).accent.r == ui::ThemeFor(true, ui::AccentSystem).accent.r);

    assert(ui::ScalePx(24, 96) == 24);
    assert(ui::ScalePx(24, 144) == 36);
    assert(ui::ScalePx(24, 192) == 48);
    assert(ui::ScalePx(0, 96) == 1);

    std::puts("ui_theme_test: all passed");
    return 0;
}
```

- [ ] **Step 2: Ver que falla**

Run: `make test-ui-theme` → FAIL (`theme.h` no existe).

- [ ] **Step 3: Implementar theme/canvas/window**

`ThemeFor(light, choice)` devuelve las paletas del spec y resuelve accent desde el preset o DwmGetColorizationColor (dinámico vía GetProcAddress, fallback Rosa). `ScalePx` = `lround(logical * dpi / 96.0)` con mínimo 1. `UiFont` cachea por `(role,dpi)` con `CreateFontW` (Segoe UI Variable Text, fallback Segoe UI; Title 20, Section 14 semibold, Body 13, Caption 11). `Canvas.Begin` crea un DIB de memoria del tamaño del cliente y `End` hace `BitBlt` al HDC destino; `RoundRect` usa `RoundRect` de GDI con pincel/pluma temporales; `Text`/`Glyph` usan `DrawTextW`/`ExtTextOutW` con `SetBkMode(TRANSPARENT)`. `window.cpp`: `EnableDarkTitleBar` usa `DwmSetWindowAttribute(DWMWA_USE_IMMERSIVE_DARK_MODE)` con fallback silencioso; `ApplyWindowCorners` usa `DWMWA_WINDOW_CORNER_PREFERENCE` en Win11 y `SetWindowRgn` con región redondeada como fallback.

- [ ] **Step 4: Verde y commit**

Run: `make test-ui-theme` → PASS; `make test` → verde.
```bash
git add src/ui/theme.h src/ui/theme.cpp src/ui/canvas.h src/ui/canvas.cpp src/ui/window.h src/ui/window.cpp tests/ui_theme_test.cpp Makefile
git commit -m "feat: UI theme and double-buffered canvas"
```

---

### Task 2: Modelo de filas y layout

**Files:**
- Create: `src/ui/rows.h`, `src/ui/rows.cpp`
- Create: `tests/ui_rows_test.cpp`
- Modify: `Makefile` (target `test-ui-rows`)

**Interfaces:**
- Produces: `enum class RowKind : uint8_t { Section, Toggle, Radio, Choice, Action, Separator };`
- Produces: `struct Row { RowKind kind; std::wstring label, value; bool checked, enabled; int id; RECT hit{}; };`
- Produces: `int RowHeight(RowKind kind, int dpi);`
- Produces: `int HitTestRows(const std::vector<Row>& rows, int x, int y);` (-1 si ninguna)
- Produces: `void DrawRow(Canvas&, const Theme&, const Row&, bool hover, bool focus, int dpi);`

- [ ] **Step 1: Test que falla**

```cpp
#include "../src/ui/rows.h"
#include <cassert>
#include <cstdio>

int main() {
    using namespace ui;
    assert(RowHeight(RowKind::Section, 96) == 36);
    assert(RowHeight(RowKind::Toggle, 96) == 40);
    assert(RowHeight(RowKind::Separator, 96) == 9);
    assert(RowHeight(RowKind::Toggle, 144) == 60);

    std::vector<Row> rows(3);
    rows[0].kind = RowKind::Toggle; rows[0].hit = RECT{0, 0, 200, 40};
    rows[1].kind = RowKind::Separator; rows[1].hit = RECT{0, 40, 200, 49};
    rows[2].kind = RowKind::Action; rows[2].hit = RECT{0, 49, 200, 89};
    assert(HitTestRows(rows, 10, 10) == 0);
    assert(HitTestRows(rows, 10, 45) == -1);
    assert(HitTestRows(rows, 10, 60) == 2);
    assert(HitTestRows(rows, -1, 10) == -1);
    assert(HitTestRows(rows, 10, 200) == -1);

    std::puts("ui_rows_test: all passed");
    return 0;
}
```

- [ ] **Step 2: Ver que falla y luego implementar**

Run: `make test-ui-rows` → FAIL. Implementar alturas: Section 36, Toggle/Radio/Choice/Action 40, Separator 9 (escaladas por `ScalePx`). `HitTestRows` ignora separadores y devuelve el índice cuyo `hit` contiene el punto. `DrawRow`: sección con texto apagado en mayúsculas; toggle con switch (fondo acento si `checked`, perilla blanca); radio con círculo y punto; choice con valor a la derecha y chevron; action con texto acento; hover/focus con `RoundRect` de 8 px.

- [ ] **Step 3: Verde y commit**

Run: `make test-ui-rows` → PASS; `make test` → verde.
```bash
git add src/ui/rows.h src/ui/rows.cpp tests/ui_rows_test.cpp Makefile
git commit -m "feat: UI rows model, layout and hit testing"
```

---

### Task 3: Ventana de configuración (shell) y host

**Files:**
- Create: `src/ui/settings_host.h`
- Create: `src/ui/settings_window.h`, `src/ui/settings_window.cpp`
- Modify: `src/main.cpp` (implementar `AppSettingsHost`, flag `--settings`)

**Interfaces:**
- Produces: `ui::SettingsSnapshot` con todos los valores actuales (ver Tasks 4-6), `version`, y `std::vector<DeviceItem> devices`, `monitors`, `languages`.
- Produces: `class ui::SettingsHost` con `Snapshot()` y: `SetAutostart`, `SetWidgetMode`, `SetBrandColors`, `SetWidgetBackground`, `SetStacked`, `SetGroupTemps`, `SetRecordHistory`, `SetHideLastKnown`, `SetShowDisconnected`, `SetTempAlerts`, `SetUsageAlerts`, `SetOpenCodeColors`, `SetAutoUpdate`, `SetLabelStyle`, `SetPollSeconds`, `SetMetricIntervalMs`, `SetDiskDisplay`, `SetTempThreshold`, `SetUsageThreshold`, `SetMetricWhere`, `SetAiDisplay`, `SetMonitor`, `SetLanguage`, `SetDeviceHidden`, `MoveDevice`, `RenameDevice`, `ResetDeviceName`, `SetDeviceAlert`, `OpenDeviceHistory`, `OpenLanguageFolder`, `CheckForUpdates`, `OpenCredits`, `OpenRepository`, `OpenTaskManager`, `Quit`.
- Produces: `enum class ui::SectionId : uint8_t { General, Appearance, Metrics, Alerts, Devices, Updates, About };` y `bool ui::SectionDirty(const SettingsSnapshot& draft, const SettingsSnapshot& saved, SectionId)` (puro, en `settings_window.h`).
- Produces: `SettingsHost::ApplySection(SectionId, const SettingsSnapshot& draft)` — única vía de persistencia de ajustes; los setters por opción quedan como detalle interno de `AppSettingsHost`.
- Produces: `void ui::ShowSettings(HWND owner, SettingsHost* host, HINSTANCE inst);` y `void ui::CloseSettings();`

- [ ] **Step 1: Interfaz y shell**

`SettingsHost` declara métodos virtuales puros para: apariencia/general/métricas/alertas, dispositivos (por `std::wstring key`), idioma, monitor, updates, task manager y quit. `settings_window.cpp` crea una ventana `WS_OVERLAPPEDWINDOW` 980x640 (mínimo 820x560), `DWMWA_USE_IMMERSIVE_DARK_MODE`, barra lateral plana de 220 px con 7 secciones (icono Fluent 16 px + etiqueta; seleccionado relleno de acento con texto blanco; punto de acento si la sección está sucia) y contenido placeholder. Singleton: si ya existe, `SetForegroundWindow`.

- [ ] **Step 2: Implementar `AppSettingsHost` en `main.cpp`**

Cada getter lee los globals existentes; `ApplySection` aplica los campos de la sección llamando a las funciones actuales (`SetAutostart`, `SetMode`, `SetWidgetMonitor`, `SetBrandColors`, `SetStacked`, `SetWidgetBackground`, `SetLanguage`, `SaveMetricsWhere`, etc.). Para dispositivos: `ToggleHidden`, `MoveEntry`, `RenameDevice`, `ResetDeviceName`, `SetAlertOverride`, `battery_history::Show`. Compilar exige que existan todos los setters de Tasks 4-6; en esta tarea se implementan solo los de General/Apariencia y los demás devuelven sin efecto hasta su tarea.

- [ ] **Step 3: Abrir/cerrar**

Flag `--settings`: si ya hay una instancia (mutex `Local\WirelessBatteryTray`), le envía un mensaje `WM_APP+30` para abrir la ventana y sale; si no hay instancia, arranca la app normal y abre la ventana al iniciar (mismo camino que el menú). `WM_CLOSE` destruye la ventana sin `PostQuitMessage` cuando la app corre normalmente.

- [ ] **Step 4: Verificación**

Run: `build.bat 1.1.9 dev`; `Monitor.exe --settings`.
Expected: ventana oscura con barra lateral y 7 secciones; Esc/close la cierra; abrir de nuevo no duplica; `Monitor.exe --quit` sigue cerrando la app normalmente.

- [ ] **Step 5: Commit**

```bash
git add src/ui/settings_host.h src/ui/settings_window.h src/ui/settings_window.cpp src/main.cpp
git commit -m "feat: settings window shell and host interface"
```

---

### Task 4: Secciones General, Apariencia, Actualizaciones y Acerca de

**Files:**
- Modify: `src/ui/settings_window.cpp`
- Modify: `src/main.cpp` (host setters)

**Interfaces:**
- Consumes: `Row`, `DrawRow`, `SettingsHost`.

- [ ] **Step 1: General**

Filas: `Start with Windows` (toggle), `Show on the taskbar` (radio) vs `Notification area` (radio), `Show the widget on` (choice: All/Main/monitor), `Move left`/`Move right`/`Reset position` (actions), `Hide last known / asleep devices` (toggle), `Show disconnected devices` (toggle), `Record battery history` (toggle), `Language` (choice con lista).

- [ ] **Step 2: Apariencia**

Filas: `Brand colors` (toggle), `Background behind taskbar text` (toggle), `Icons above percentages` (toggle), `Component label` (choice Icon/Word/Both), `Group temperature with usage` (toggle), `Accent color` (choice Rosa/Azul/Violeta/Verde/Naranja/Rojo/Sistema; al Guardar se re-tematiza la ventana).

**Actualizaciones:** `Check for updates automatically` (toggle) y `Check for updates now` (action). **Acerca de:** versión (`Snapshot().version`), `Licenses and credits` (abre `installer/THIRD_PARTY_NOTICES.txt`), `Open repository` (abre la URL del repo).

- [ ] **Step 3: Persistencia y acciones**

`CheckForUpdates` y `OpenCredits`/`OpenRepository` son métodos del host; reutilizan la lógica existente de `ID_UPDATE` y `ShellExecuteW`. Para CPU temp, extraer el bloque de `ID_CPU_TEMP_ON` a `EnableCpuTemp()` y llamarlo desde el host y el handler.

Las filas mutan solo el borrador de la ventana (sin tocar registro ni franja). Guardar llama `ApplySection(section, draft)`; Descartar recarga la sección desde `Snapshot()`. Las acciones inmediatas (mover, reset) ejecutan al instante y no ensucian.

- [ ] **Step 4: Verificación**

Run: `build.bat 1.1.9 dev`; abrir `--settings`; cambiar cada opción; reiniciar y confirmar que persiste; comparar con el menú viejo para los mismos valores.

- [ ] **Step 5: Commit**

```bash
git add src/ui/settings_window.cpp src/main.cpp
git commit -m "feat: General and Appearance settings sections"
```

---

### Task 5: Secciones Métricas y Alertas

**Files:**
- Modify: `src/ui/settings_window.cpp`
- Modify: `src/main.cpp` (host setters)

- [ ] **Step 1: Métricas**

Por cada `Id` de `kMetrics`: una fila `Choice` con `Taskbar / Notification area / Hidden` (host `SetMetricWhere(id, where)`). Además: `Refresh rate` (1/2/5 s), `Disk space shows` (Free GB / Free % / Used %), `OpenCode Go shows`, `Antigravity Gemini shows`, `Antigravity Claude/GPT shows` (All/5h/Weekly/Monthly según corresponda), `Color by usage` (toggle), `Turn on CPU temperature...` (action).

- [ ] **Step 2: Alertas**

`Temperature alerts` (toggle) + `Temperature alerts at` (70/75/80 °C), `Usage alerts` (toggle) + `Usage alerts at` (85/90/95 %). Los umbrales por dispositivo viven en Dispositivos.

- [ ] **Step 3: Verificación**

Run: `build.bat`; cambiar ubicación de una métrica y ver la franja; cambiar ventana AI y ver el texto; reiniciar y confirmar persistencia; verificar que las alertas siguen disparando con el umbral elegido.

- [ ] **Step 4: Commit**

```bash
git add src/ui/settings_window.cpp src/main.cpp
git commit -m "feat: Metrics and Alerts settings sections"
```

---

### Task 6: Sección Dispositivos

**Files:**
- Modify: `src/ui/settings_window.cpp`
- Modify: `src/main.cpp` (host: snapshot de dispositivos y acciones)

- [ ] **Step 1: Lista y detalle**

Columna izquierda de la sección: filas por dispositivo (`name — percent% — status`), seleccionables. Detalle a la derecha: toggle `Show on taskbar/tray`, acciones `Move up/down`, `Rename device...`, `Reset to original name`, `Battery alerts` (choice: default 15 % / off / 10/15/20/25/30), `Battery history...`. Cada acción usa `DeviceItem.key`.

- [ ] **Step 2: Refresco**

El snapshot se reconstruye al abrir la sección y tras cada acción; si el dispositivo desaparece, se selecciona el primero disponible o se muestra un estado vacío. El toggle de mostrar y el umbral de alerta son borrador de la sección (persist al Guardar); renombrar, mover y resetear son acciones inmediatas que no ensucian.

- [ ] **Step 3: Verificación**

Run: `Monitor.exe --demo --settings`; renombrar, mover, ocultar y abrir historial de un dispositivo de demo; confirmar que la acción recae sobre ese dispositivo y no sobre otro; repetir con un dispositivo real.

- [ ] **Step 4: Commit**

```bash
git add src/ui/settings_window.cpp src/main.cpp
git commit -m "feat: Devices settings section"
```

---

### Task 7: Integración, menú reducido y cierre

**Files:**
- Modify: `src/main.cpp` (menú nativo reducido y apertura de la ventana)
- Modify: `lang/es.txt`, `lang/_template.txt`, `README.md`, `docs/monitor-spec.md`

- [ ] **Step 1: Menú nativo reducido**

`ShowMenu` queda con: `Open Monitor`, `Battery history` (submenú por dispositivo con historial), `Update now`, `Open Task Manager`, separador, `Exit`. Se eliminan los submenús de configuración (Dispositivos, Apariencia, Métricas, Alertas, Idioma, autostart). El clic izquierdo del widget sigue abriendo el Administrador de tareas.

- [ ] **Step 2: Entradas**

Agregar `Open Monitor` al menú de bandeja y abrir la ventana con doble clic en el icono de bandeja (si hoy no tiene acción, conservar la existente; documentarlo).

- [ ] **Step 3: i18n y docs**

Claves nuevas en `es.txt`/`_template.txt`; README: sección de configuración con captura nueva; spec: marcar la entrega A como implementada.

- [ ] **Step 4: Verificación final**

Run: `make test` → verde; `build.bat 1.1.9 dev`; abrir la ventana, recorrer las 7 secciones, cambiar una opción SIN guardar y confirmar que la franja no cambia, Guardar y confirmar persistencia tras reiniciar, cambiar el acento entre un preset y Sistema, cerrar con cambios sin guardar y responder al diálogo; `--quit` cierra; el widget y la bandeja siguen funcionando.

- [ ] **Step 5: Commit**

```bash
git add src/main.cpp lang/es.txt lang/_template.txt README.md docs/monitor-spec.md
git commit -m "feat: settings window replaces menu configuration"
```

---

## Self-review

- Cobertura del spec: kit, ventana, secciones, guardado inmediato, menú reducido y clic izquierdo intacto.
- Interfaces consistentes: `ThemeFor`, `ScalePx`, `Row`, `HitTestRows`, `SettingsHost`, `ShowSettings` se usan con la misma firma en todas las tareas.
- Tests puros para tema, escalado, alturas y hit-testing; el resto es verificación visual/manual.
- Accesibilidad UIA queda explícitamente fuera; el teclado se implementa en Task 3 (Tab/flechas/Enter/Esc).