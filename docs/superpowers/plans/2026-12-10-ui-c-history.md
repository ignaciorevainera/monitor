# UI propia C — Historial de batería rediseñado — Plan de implementación

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Reemplazar la ventana de historial por una vista con el lenguaje visual nuevo: selector de dispositivo, pestañas 24 h/7 d/30 d, gráfico con relleno y tooltip, y columnas planas de mínimo/máximo/cambio/autonomía.

**Architecture:** Se conserva el almacenamiento y la política de `battery_history`; se expone `Samples(key, days)` y `Clear(key)` y se agrega `ui/history_window` que dibuja con `ui::Canvas`/`ui::Theme`.

**Tech Stack:** C++17, Win32, GDI, MinGW-w64.

**Spec:** `docs/superpowers/specs/2026-12-10-ui-redesign-design.md`

## Global Constraints

- C++17, Win32, GDI; cero dependencias nuevas.
- Datos y retención de 30 días sin cambios; nada nuevo se persiste.
- DPI por monitor; RTL con `i18n::Rtl()`.
- Textos con `T()`/`TF()`; claves en `lang/es.txt` y `_template.txt`.
- No tocar `src/linux/`.

## Review Focus

1. Historial vacío: estado vacío legible, sin ejes ni gráfico roto. Verificación en Task 2.
2. Un solo sample: se dibuja el punto (y una línea plana), no una división por cero. Test de `ChartYFor`/`NearestIndex` en Task 2.
3. 30 días con el máximo de samples (16 000) scrollea y repinta fluido: sin crear pluma/pincel por punto. Revisión de código y prueba con `--demo`.
4. El selector lista solo dispositivos con datos y conserva el seleccionado al cambiar de pestaña.
5. Borrar historial pide confirmación y refresca la vista al instante.

---

### Task 1: Acceso a datos y shell de la ventana

**Files:**
- Modify: `src/battery_history.h`, `src/battery_history.cpp`
- Create: `src/ui/history_window.h`, `src/ui/history_window.cpp`
- Modify: `src/main.cpp` (abrir con la lista de dispositivos)

**Interfaces:**
- Produces: `std::vector<battery_history::Sample> battery_history::Samples(const std::wstring& key, int days);`
- Produces: `void battery_history::Clear(const std::wstring& key);`
- Produces: `struct ui::HistoryDevice { std::wstring key, name; };`
- Produces: `void ui::ShowHistory(HWND owner, std::vector<HistoryDevice> devices, const std::wstring& key);`
- `battery_history::Show(owner, key, name)` delega en `ui::ShowHistory` con la lista actual.

- [ ] **Step 1: Exponer datos**

`Samples` devuelve las muestras del dispositivo dentro de la ventana de días, en orden ascendente, reusando `Store::For`. `Clear` borra el dispositivo del store y reescribe el archivo. No cambiar el formato ni la retención.

- [ ] **Step 2: Shell**

Ventana `WS_OVERLAPPEDWINDOW`, 900x600 (mínimo 720x480), tema oscuro por `AppsUseLightTheme`, título `Monitor: <device>`, selector de dispositivo (choice), pestañas 24 h/7 d/30 d, botón `Clear device history`, área de gráfico y tarjetas. Reusa `ui::Theme`, `ui::Canvas`, `ui::Row` y `ApplyWindowCorners`.

- [ ] **Step 3: Verificación**

Run: `build.bat 1.1.9 dev`; abrir historial desde el menú de un dispositivo real y desde `--demo`; cambiar de dispositivo y pestaña; cerrar y reabrir.

- [ ] **Step 4: Commit**

```bash
git add src/battery_history.h src/battery_history.cpp src/ui/history_window.h src/ui/history_window.cpp src/main.cpp
git commit -m "feat: history window shell with device selector"
```

---

### Task 2: Gráfico, tooltip y estadísticas

**Files:**
- Create: `src/ui/history_chart.h`, `src/ui/history_chart.cpp`
- Create: `tests/ui_history_chart_test.cpp`
- Modify: `src/ui/history_window.cpp`
- Modify: `Makefile` (target `test-ui-history-chart`)

**Interfaces:**
- Produces: `int ui::ChartYFor(int percent, RECT plot);`
- Produces: `int ui::NearestSampleIndex(const std::vector<battery_history::Sample>&, RECT plot, int x);`
- Produces: `void ui::DrawHistoryChart(Canvas&, const Theme&, RECT plot, const std::vector<battery_history::Sample>&, int hoverIndex, int dpi);`

- [ ] **Step 1: Test que falla**

```cpp
#include "../src/ui/history_chart.h"
#include <cassert>
#include <cstdio>

int main() {
    RECT plot{0, 0, 100, 100};
    assert(ui::ChartYFor(100, plot) == 0);
    assert(ui::ChartYFor(50, plot) == 50);
    assert(ui::ChartYFor(0, plot) == 100);

    std::vector<battery_history::Sample> s(3);
    s[0].timestamp = 0; s[0].percent = 80;
    s[1].timestamp = 10; s[1].percent = 60;
    s[2].timestamp = 20; s[2].percent = 40;
    assert(ui::NearestSampleIndex(s, plot, 0) == 0);
    assert(ui::NearestSampleIndex(s, plot, 10) == 1);
    assert(ui::NearestSampleIndex(s, plot, 20) == 2);
    assert(ui::NearestSampleIndex(s, plot, 99) == 2);
    std::vector<battery_history::Sample> one(1);
    one[0].timestamp = 0; one[0].percent = 50;
    assert(ui::NearestSampleIndex(one, plot, 50) == 0);

    std::puts("ui_history_chart_test: all passed");
    return 0;
}
```

- [ ] **Step 2: Ver que falla e implementar**

Run: `make test-ui-history-chart` → FAIL. `ChartYFor`: `plot.bottom - (clamp(percent,0,100) * (plot.bottom - plot.top) / 100)`. `NearestSampleIndex`: mapea x al rango temporal [primera, última] y devuelve el índice más cercano; con un solo sample devuelve 0; con vector vacío devuelve -1.

`DrawHistoryChart`: grilla horizontal 0/50/100 con texto apagado, área rellena bajo la curva en un color precalculado (acento mezclado con el fondo, sin alpha), polilínea de 2 px, punto y tooltip (hora + `N%`) en el sample bajo el mouse. Reusar una sola pluma y un solo pincel por repintado.

- [ ] **Step 3: Estadísticas**

Columnas planas (sin contenedoras): mínimo, máximo, último, cambio desde el inicio del período y autonomía estimada (reusar `runtime_estimate.h`). Estado vacío: "No history yet" centrado. Un solo sample: punto y "sin datos suficientes" para la autonomía.

- [ ] **Step 4: Verificación**

Run: `make test-ui-history-chart` → PASS; `make test` → verde; `--demo` abre el historial con datos sintéticos; mover el mouse sobre el gráfico muestra tooltip; cambiar 24 h/7 d/30 d ajusta ejes y estadísticas.

- [ ] **Step 5: Commit**

```bash
git add src/ui/history_chart.h src/ui/history_chart.cpp tests/ui_history_chart_test.cpp src/ui/history_window.cpp Makefile
git commit -m "feat: history chart, tooltip and summary cards"
```

---

### Task 3: Confirmación de borrado, i18n y cierre

**Files:**
- Modify: `src/ui/history_window.cpp`, `src/battery_history.cpp`
- Modify: `lang/es.txt`, `lang/_template.txt`, `README.md`

- [ ] **Step 1: Borrado seguro**

`Clear device history` abre un diálogo de confirmación (usar el patrón de `MessageBoxW` con `MB_YESNO` si el estilo custom no justifica un modal propio); al confirmar, `Clear(key)` y refrescar; el selector se actualiza si el dispositivo quedó sin datos.

- [ ] **Step 2: i18n**

Claves para pestañas, tarjetas, estado vacío, tooltip y confirmación, en `es.txt` y `_template.txt`. `RefreshLanguage` de la ventana nueva actualiza textos sin cerrar.

- [ ] **Step 3: Docs y verificación final**

README: captura nueva del historial y descripción de pestañas/tarjetas. `make test` verde; `build.bat 1.1.9 dev`; probar historial real y demo; borrar y confirmar; reiniciar y verificar persistencia de los 30 días.

- [ ] **Step 4: Commit**

```bash
git add src/ui/history_window.cpp src/battery_history.cpp lang/es.txt lang/_template.txt README.md
git commit -m "feat: redesigned battery history with clear confirmation"
```

---

## Self-review

- Cobertura: datos, shell, selector, pestañas, gráfico, tooltip, estadísticas, borrado, i18n y docs.
- Interfaces consistentes: `Samples`/`Clear`/`HistoryDevice`/`ShowHistory`/`ChartYFor`/`NearestSampleIndex` se usan igual en todas las tareas.
- Tests puros para el mapeo del gráfico; el resto es verificación visual/manual con datos demo y reales.