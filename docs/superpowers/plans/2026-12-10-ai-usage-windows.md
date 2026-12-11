# Ventanas de uso AI por proveedor — Plan de implementación

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Mostrar por separado las ventanas de 5 h, semanal (y mensual en OpenCode) de OpenCode, Antigravity Gemini y Antigravity Claude/GPT, con un selector de ventana por proveedor.

**Architecture:** Se unifica `AiUsage` para representar cualquier proveedor (`percent = -1` = ventana ausente) y se extiende `AiDisplay` conservando los valores ya guardados. Antigravity pasa a parsear sus dos grupos en dos `AiUsage`. Se agrega una tercera métrica, un logo Claude y un submenú de ventana por métrica.

**Tech Stack:** C++17, Win32, WinHTTP, MinGW-w64, tests assert-based con `make`.

**Spec:** `docs/superpowers/specs/2026-12-10-ai-usage-windows-design.md`

## Global Constraints

- C++17, MinGW-w64; cero dependencias nuevas.
- Tokens: read-only, refresh en memoria, `SecureZeroMemory`; nunca imprimir tokens.
- Strings visibles con `T()`/`TF()`; traducción en `lang/es.txt`.
- Nuevas métricas: `Where::Hidden` por defecto.
- Config vieja (10 bytes) debe seguir cargando; el slot 10 queda en el default `Hidden`.
- No tocar `src/linux/` ni `linux/Makefile.linux`.
- Valores de `AiDisplay` persistidos: `All=0`, `Monthly=1`, `FiveHour=2`, `Weekly=3`.

## Review Focus

1. Ventana ausente (`percent == -1`) nunca se muestra como `0 %` ni rompe `All`. Test en Task 1.
2. El valor guardado `1` sigue significando `Monthly` para OpenCode. Test en Task 1 y verificación en Task 5.
3. Los buckets `3p-*` nunca se muestran como Gemini ni al revés. Test en Task 2.
4. `disabled` o `remainingFraction` omitido ⇒ 100 % usado. Test en Task 2.
5. Config de 10 bytes con la métrica nueva en `Hidden`. Test en Task 4 (`ParseConfig`).

---

### Task 1: Modelo de ventanas (`AiDisplay`)

**Files:**
- Modify: `src/metrics/ai_usage.h`
- Modify: `src/metrics/ai_usage.cpp`
- Modify: `tests/ai_usage_test.cpp`

**Interfaces:**
- Produces: `enum class AiDisplay : uint8_t { All = 0, Monthly = 1, FiveHour = 2, Weekly = 3 };`
- Produces: `FormatAiUsage(const AiUsage&, AiDisplay)`, `AiPercent(const AiUsage&, AiDisplay)`, `AiSeverity(const AiUsage&)` con la semántica de ventanas ausentes.

- [ ] **Step 1: Extender el test**

Agregar a `tests/ai_usage_test.cpp`, antes del `puts` final:

```cpp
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
```

Renombrar en el test existente `AiDisplay::MonthlyOnly` por `AiDisplay::Monthly`.

- [ ] **Step 2: Ver que falla**

Run: `make test-ai-usage`
Expected: FAIL de compilación (`FiveHour`/`Weekly` no existen).

- [ ] **Step 3: Implementar**

En `ai_usage.h`, reemplazar `MonthlyOnly` por `Monthly` y agregar `FiveHour = 2, Weekly = 3`.

En `ai_usage.cpp`:

- `FormatAiUsage(ai, display)`: si `!ai.ok` ⇒ `L"--"`. Si `display == All`, unir con `/` solo los `meter[i].percent >= 0` en orden 5 h, semanal, mensual; si no hay ninguno ⇒ `L"--"`. Si es una ventana, devolver `N%` o `L"--"` si `percent < 0`.
- `AiPercent(ai, display)`: `!ai.ok` ⇒ -1; `All` ⇒ máximo de las presentes o -1; ventana ⇒ su `percent` (o -1).
- `AiSeverity`: sin cambios de firma; ignorar `percent < 0`.

- [ ] **Step 4: Verde y commit**

Run: `make test-ai-usage` → PASS. Run: `make test` → verde.
```bash
git add src/metrics/ai_usage.h src/metrics/ai_usage.cpp tests/ai_usage_test.cpp
git commit -m "feat: per-window AI display model"
```

---

### Task 2: Antigravity Gemini y Claude/GPT en dos `AiUsage`

**Files:**
- Modify: `src/metrics/antigravity_usage.h`
- Modify: `src/metrics/antigravity_usage_model.cpp`
- Modify: `src/metrics/antigravity_usage.cpp`
- Modify: `src/metrics/metrics.h` (`Snapshot` fields)
- Modify: `src/metrics/metrics_sampler.cpp`
- Modify: `src/main.cpp` (call sites mínimos para compilar)
- Modify: `tests/antigravity_usage_test.cpp`

**Interfaces:**
- Consumes: `AiUsage`, `AiDisplay`, `FormatAiUsage`, `AiSeverity` de Task 1.
- Produces: `bool ParseAntigravityQuota(const std::string& json, AiUsage& gemini, AiUsage& claudeGpt);`
- Produces: `bool FetchAntigravityUsage(AiUsage& gemini, AiUsage& claudeGpt);`
- Produces: `bool AntigravitySnapshot(AiUsage& gemini, AiUsage& claudeGpt);`
- Produces: `Snapshot::ag` y `Snapshot::agClaude` (ambos `AiUsage`); se elimina `AntigravityUsage`, `FormatAntigravityUsage`, `AntigravitySeverity`.

- [ ] **Step 1: Reescribir los tests de quota**

En `tests/antigravity_usage_test.cpp`, conservar los tests de credencial/RFC/base64 y reemplazar el bloque de quota por:

```cpp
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
assert(!ParseAntigravityQuota(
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
```

- [ ] **Step 2: Ver que falla**

Run: `make test-antigravity-usage`
Expected: FAIL de compilación (`ParseAntigravityQuota` no existe).

- [ ] **Step 3: Implementar el parser**

En `antigravity_usage.h`: borrar `AntigravityUsage`, `FormatAntigravityUsage`, `AntigravitySeverity`; cambiar las firmas de fetch/snapshot a doble `AiUsage`.

En `antigravity_usage_model.cpp`, `ParseAntigravityQuota`:

- Resetear `gemini` y `claudeGpt` a `AiUsage{}` con `error = AiError::Parse`.
- Localizar grupos por `displayName`: contiene `Gemini` ⇒ Gemini; contiene `Claude` o `GPT` ⇒ Claude/GPT. Sin nombre, clasificar por `bucketId`: `3p` ⇒ Claude/GPT; `gemini` ⇒ Gemini.
- Por grupo, buscar bucket de 5 h (`window == "5h"` o id termina `-5h`) y semanal (`window == "weekly"` o id termina `-weekly`); llenar `meter[0]` y `meter[1]`; `meter[2].percent = -1`.
- `disabled == true` o `remainingFraction` ausente ⇒ `percent = 100`; si no `clamp(0, 100, lround((1 - f) * 100))`. `resetsAt` = `resetTime` crudo (puede quedar vacío).
- Un grupo presente con al menos un bucket ⇒ `ok = true`; grupo ausente ⇒ `ok = false`, `error = Parse`. Los errores HTTP/credencial se aplican a ambos.

- [ ] **Step 4: Fetch, worker y snapshot**

- `FetchAntigravityUsage(AiUsage& gemini, AiUsage& claudeGpt)`: ante error de credencial/HTTP, asignar el mismo `AiUsage{error}` a ambos y devolver false. Con respuesta 200, `ParseAntigravityQuota`.
- Cachear ambos en el worker bajo el mismo lock; `AntigravitySnapshot` copia los dos.
- `TakeSnapshot`: `out.ag = gemini` y `out.agClaude = claudeGpt`; por ahora solo `ok[Id::AntigravityUsage] = gemini.ok` y `val[...] = AiPercent(gemini, AiDisplay::All)` (el slot de la tercera métrica llega en Task 4).

- [ ] **Step 5: Call sites mínimos en `main.cpp`**

Para que compile sin adelantar Task 4:
- `AntigravityTip(const metrics::AiUsage&)` y `AntigravityErrorReason` sin cambios de texto.
- En `UpdateWidget`/`ApplyMetricTray`, reemplazar `FormatAntigravityUsage(g_metricSnap.ag)` por `metrics::FormatAiUsage(g_metricSnap.ag, metrics::AiDisplay::All)` y `AntigravitySeverity(...)` por `metrics::AiSeverity(...)`.
- `--ag-usage`: imprimir `antigravity gemini=<5h>/<wk> claude=<5h>/<wk>` usando `FormatAiUsage(..., All)`; error ⇒ `antigravity error=<name>`.

- [ ] **Step 6: Verde, verificación live y commit**

Run: `make test-antigravity-usage` → PASS; `make test` → verde.
Run: `build.bat 1.1.9 dev` y `Monitor.exe --ag-usage` desde cmd.
Expected: `antigravity gemini=9/31 claude=0/0` (±1).
```bash
git add src/metrics/antigravity_usage.h src/metrics/antigravity_usage_model.cpp src/metrics/antigravity_usage.cpp src/metrics/metrics.h src/metrics/metrics_sampler.cpp src/main.cpp tests/antigravity_usage_test.cpp
git commit -m "feat: Antigravity Gemini and Claude/GPT usage windows"
```

---

### Task 3: Logo de Claude

**Files:**
- Create: `third_party/claude/claude-logo-transparent-light.png`, `-dark.png`, `-light-square.png`, `-dark-square.png`
- Create: `scripts/make-claude-icon.ps1`
- Create: `src/claude_icon_data.cpp`, `src/claude_icon.h`, `src/claude_icon.cpp`
- Create: `tests/claude_icon_test.cpp`
- Modify: `.gitignore`, `Makefile`, `installer/THIRD_PARTY_NOTICES.txt`, `README.md`

**Interfaces:**
- Produces: `namespace claude_icon { struct Sprite { int w, h; const uint32_t* pixels; }; const Sprite& Strip(bool light, int want); const Sprite& Square(bool light, int want); HICON CreateSquareIcon(bool light, int size); }`

- [ ] **Step 1: Rasterizar los assets**

Fuente: `C:\Users\Ignacio Revainera\Downloads\claude-mono.svg` (sin `fill`; tinta negra por defecto).
Generar con Edge headless (`--headless=new --screenshot=... --window-size=512,512 --default-background-color=00000000`), transparente:
- light: `fill="#202124"`
- dark: `fill="#FFFFFF"`
Verificar alpha y esquinas transparentes antes de seguir.

- [ ] **Step 2: Generador y módulo**

Clonar `scripts/make-antigravity-icon.ps1` como `scripts/make-claude-icon.ps1` (namespace `claude_icon_data`, `third_party/claude`), con strip cuadrado 12/16/20/24/32/48 y square 16/20/24/32/40/48. Generar `src/claude_icon_data.cpp`. Clonar `src/antigravity_icon.h/.cpp` como `src/claude_icon.*`.

- [ ] **Step 3: Test y build**

`tests/claude_icon_test.cpp`: mismo patrón que `tests/antigravity_icon_test.cpp` (12x12 strip, 48 máximo, square 24, tinta blanca >200 en dark, negra <64 en light, `CreateSquareIcon` no nulo).
Makefile: target `test-claude-icon` + `test:` + `.PHONY`.
`.gitignore`: agregar `!third_party/claude/`.

- [ ] **Step 4: Avisos**

`installer/THIRD_PARTY_NOTICES.txt`: entrada "Claude Brand Assets" (marca de Anthropic; usado solo para identificar el pool Claude/GPT de Antigravity; sin respaldo; variantes monocromas; sprites por `scripts/make-claude-icon.ps1`).
`README.md`: crédito de una línea junto al de Antigravity.

- [ ] **Step 5: Verde y commit**

Run: `make test-claude-icon` → PASS; `make test` → verde.
```bash
git add third_party/claude scripts/make-claude-icon.ps1 src/claude_icon_data.cpp src/claude_icon.h src/claude_icon.cpp tests/claude_icon_test.cpp .gitignore Makefile installer/THIRD_PARTY_NOTICES.txt README.md
git commit -m "feat: Claude logo assets for the Antigravity Claude/GPT metric"
```

---

### Task 4: Tercera métrica y selector de ventana por proveedor

**Files:**
- Modify: `src/metrics/metrics.h` (Id, kCount, default)
- Modify: `src/metrics/metrics_sampler.cpp`
- Modify: `src/main.cpp`
- Modify: `src/widget.h`, `src/widget.cpp`

**Interfaces:**
- Consumes: `AiDisplay`, `AiUsage`, `FormatAiUsage`, `AiPercent`, `AiSeverity`, `claude_icon`, `antigravity_icon`.
- Produces: `Id::AntigravityClaudeUsage`, `kCount = 11`, `WidgetItem::logo` con `enum class Logo { None, OpenCode, Antigravity, Claude }`.

- [ ] **Step 1: Slot de la métrica**

`metrics.h`: agregar `AntigravityClaudeUsage` al final del enum; `kCount = 11`; último default `Where::Hidden`.

Test en `tests/metrics_test.cpp`:
```cpp
assert(static_cast<int>(metrics::Id::AntigravityClaudeUsage) == 10);
assert(metrics::kCount == 11);
metrics::Config cfg{};
const uint8_t old10[10] = { 0, 0, 0, 0, 0, 0, 2, 0, 2, 2 };
assert(metrics::ParseConfig(old10, sizeof(old10), cfg));
assert(cfg.where[10] == metrics::Where::Hidden);
```

- [ ] **Step 2: `WidgetItem` con logo**

`widget.h`: reemplazar `openCodeLogo` y `antigravityLogo` por `Logo logo = Logo::None;` y `enum class Logo : uint8_t { None = 0, OpenCode, Antigravity, Claude };`.
`widget.cpp`: incluir `claude_icon.h`; en `Layout`, elegir el sprite con un `switch (it.logo)` (`opencode_icon::Strip`, `antigravity_icon::Strip`, `claude_icon::Strip`, todos `Px(16)` salvo OpenCode `Px(12)`); comparar `x.logo != y.logo` en `SameItems`.

- [ ] **Step 3: Globals y ajustes por métrica**

En `main.cpp`:
```cpp
metrics::AiDisplay g_agDisplay = metrics::AiDisplay::All;
metrics::AiDisplay g_agClaudeDisplay = metrics::AiDisplay::All;

metrics::AiDisplay LoadAiDisplay(const wchar_t* name);
void SaveAiDisplay(const wchar_t* name, metrics::AiDisplay mode);
```
`LoadAiDisplay` mapea `0→All`, `1→Monthly`, `2→FiveHour`, `3→Weekly`; default `All`. `LoadOpenCodeDisplay()` delega en `LoadAiDisplay(L"OpenCodeDisplay")` y `SaveOpenCodeDisplay` en `SaveAiDisplay`.
Al arrancar: cargar las tres.

- [ ] **Step 4: Tercera métrica en la tabla**

`kMetrics` agrega:
```cpp
{ metrics::Id::AntigravityClaudeUsage, 0xE945, L"Antigravity Claude/GPT usage", L"CG", L"CLAUDE" },
```
`ApplyMetricTray` y `UpdateWidget`:
- `isOc`, `isAg`, `isCg`; `const AiUsage& usage` y `AiDisplay display` según la métrica.
- `valText = FormatAiUsage(usage, display)`; `sev = g_openCodeColors ? AiSeverity(usage) : 0`; `tip = AiTip(title, usage, display)`.
- `it.logo = isOc ? Logo::OpenCode : isAg ? Logo::Antigravity : isCg ? Logo::Claude : Logo::None`.
- Icono de bandeja: cache propio para Claude (mismo patrón que Antigravity); OpenCode conserva su logo.
- `AiTip(title, ai, display)` y `AiTrayTip(title, ai, display)`: en `All` listar solo ventanas presentes con su nombre; en una ventana, mostrar esa. OpenCode usa `AiErrorReason`; ambas AG usan `AntigravityErrorReason`.

- [ ] **Step 5: Verificación visual**

Run: `build.bat 1.1.9 dev`; habilitar las tres métricas en `Taskbar`; comparar con `--ag-usage`.
Expected: `OC 9/31/42`, `AG 9/31`, `CG 0/0` (valores actuales); tooltips por ventana; logos correctos.
Dejar las nuevas en `Hidden` al terminar.

- [ ] **Step 6: Commit**

```bash
git add src/metrics/metrics.h src/metrics/metrics_sampler.cpp src/main.cpp src/widget.h src/widget.cpp tests/metrics_test.cpp
git commit -m "feat: Antigravity Claude/GPT metric and per-provider logos"
```

---

### Task 5: Submenú de ventana por proveedor

**Files:**
- Modify: `src/main.cpp`

**Interfaces:**
- Consumes: `LoadAiDisplay`, `SaveAiDisplay`, `g_openCodeDisplay`, `g_agDisplay`, `g_agClaudeDisplay`.
- Produces: IDs `ID_AI_DISPLAY_FIRST + metricId * 4 + choice`.

- [ ] **Step 1: IDs y helper de menú**

Quitar del enum `ID_OPENCODE_DISPLAY_ALL/MONTHLY` (169/170) y su `case` del handler; agregar:
```cpp
ID_AI_DISPLAY_FIRST = 800,  // + metricId * 4 + slot (0 All, 1 FiveHour, 2 Weekly, 3 Monthly); 800..843 libre
```
Helper:
```cpp
void AppendAiDisplayMenu(HMENU parent, const wchar_t* label, int metricId,
                         metrics::AiDisplay current, bool hasMonthly);
```
Agrega `All periods` (slot 0), `5-hour only` (1), `Weekly only` (2) y, si `hasMonthly`, `Monthly only` (3). Los IDs son contiguos por slot: `first + slot`. Radio con `CheckMenuRadioItem(first, first + (hasMonthly ? 3 : 2), ...)`.

- [ ] **Step 2: Usarlo en el menú**

En el submenú de OpenCode: `AppendAiDisplayMenu(oc, T(L"OpenCode shows"), 8, g_openCodeDisplay, true);` y conservar las acciones de API key/color.
Agregar dos submenús junto a OpenCode:
- `Antigravity shows` (metricId 9, `g_agDisplay`, sin mensual).
- `Claude/GPT shows` (metricId 10, `g_agClaudeDisplay`, sin mensual).

- [ ] **Step 3: Handler**

```cpp
else if (cmd >= ID_AI_DISPLAY_FIRST && cmd < ID_AI_DISPLAY_FIRST + metrics::kCount * 4) {
    int metricId = (cmd - ID_AI_DISPLAY_FIRST) / 4;
    int slot = (cmd - ID_AI_DISPLAY_FIRST) % 4;
    const metrics::AiDisplay kSlotMode[4] = { metrics::AiDisplay::All, metrics::AiDisplay::FiveHour,
                                             metrics::AiDisplay::Weekly, metrics::AiDisplay::Monthly };
    metrics::AiDisplay mode = kSlotMode[slot];
    if (mode == metrics::AiDisplay::Monthly && metricId != static_cast<int>(metrics::Id::OpenCodeUsage)) return;
}
```
Guardar con el nombre de registro de cada métrica y `RedrawAll()`.

- [ ] **Step 4: Verificación**

Run: `build.bat 1.1.9 dev`.
- OpenCode: probar `All`, `5h`, `Weekly`, `Monthly`; el guardado `1` sigue mostrando mensual.
- AG Gemini y CG: probar `All`, `5h`, `Weekly`; reiniciar Monitor y confirmar que persiste.
- Confirmar que el menú no ofrece `Monthly` para AG/CG.

- [ ] **Step 5: Commit**

```bash
git add src/main.cpp
git commit -m "feat: per-provider usage window menu"
```

---

### Task 6: Traducciones, docs y cierre

**Files:**
- Modify: `lang/es.txt`, `lang/_template.txt`, `README.md`, `docs/monitor-spec.md`

- [ ] **Step 1: Strings**

Agregar a `lang/_template.txt` (vacío) y `lang/es.txt`:
```
Antigravity Claude/GPT usage = Uso de Claude/GPT de Antigravity
Antigravity shows = Antigravity muestra
Claude/GPT shows = Claude/GPT muestra
5-hour only = Solo 5 horas
Weekly only = Solo semanal
```

- [ ] **Step 2: Docs**

- README: "Diez métricas" → "Once métricas"; agregar el pool Claude/GPT de Antigravity y el selector de ventana por proveedor.
- `docs/monitor-spec.md`: agregar la métrica y el selector; actualizar el conteo.

- [ ] **Step 3: Verificación final**

Run: `make test` → verde.
Run: `build.bat 1.1.9 dev`; `Monitor.exe --ag-usage` → `antigravity gemini=<a>/<b> claude=<c>/<d>`.
Run: `git status --short` → solo archivos de este plan.

- [ ] **Step 4: Commit**

```bash
git add lang/es.txt lang/_template.txt README.md docs/monitor-spec.md
git commit -m "docs: per-provider AI usage windows"
```

---

## Self-review

- Cobertura del spec: modelo de ventanas, dos pools de Antigravity, tercera métrica, logos, selector por proveedor, compatibilidad de settings e i18n quedan en tareas 1-6.
- Tipos consistentes: `AiUsage` reemplaza a `AntigravityUsage` en todo el plan; `ParseAntigravityQuota`, `FetchAntigravityUsage` y `AntigravitySnapshot` usan la misma firma doble.
- Tests pinean las cinco Review Focus; el resto es verificación visual/manual.
- Proporción: firmas y asserts; los cuerpos quedan para el implementador.