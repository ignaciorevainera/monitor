# Uso semanal de Antigravity — Plan de implementación

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Mostrar en Monitor el porcentaje semanal usado de la cuota Gemini de Antigravity (Google AI Pro), leído de la credencial local, sin tener Antigravity corriendo.

**Architecture:** Métrica nueva `Id::AntigravityUsage` con un modelo puro (parseo/format, testeable) y un módulo Windows (Credential Manager + WinHTTP) con su propio hilo de refresco cada 5 min y snapshot cacheado, replicando el patrón de `opencode_usage.cpp`.

**Tech Stack:** C++17, Win32, WinHTTP, `CredReadW` (advapi32, ya enlazado), MinGW-w64 g++, tests assert-based con `make`.

**Spec:** `docs/superpowers/specs/2026-12-10-antigravity-weekly-usage-design.md`

## Global Constraints

- C++17, MinGW-w64; cero dependencias nuevas.
- Nunca escribir, persistir ni imprimir tokens; `SecureZeroMemory` sobre cada copia que se descarte.
- La credencial se lee read-only; el refresh vive solo en memoria.
- Sin elevación, sin procesos externos, sin tareas programadas.
- Strings visibles con `T()`/`TF()`; agregar la traducción en `lang/es.txt`.
- Default de la métrica: `Where::Hidden`; el usuario la activa desde el menú.
- El build de Linux no compila estos archivos: no tocar `src/linux/` ni `linux/Makefile.linux`.
- Endpoints: `https://daily-cloudcode-pa.googleapis.com/v1internal:{loadCodeAssist,fetchAvailableModels,retrieveUserQuotaSummary}` y `https://oauth2.googleapis.com/token`.

## Review Focus

1. `remainingFraction` omitido (proto3 lo omite en 0 %) ⇒ 100 % usado, nunca "sin dato". Test en Task 1.
2. Refresh rechazado (400/401) ⇒ `Unauthorized` sin tocar la credencial guardada. Test de la rama de error en Task 1; verificación manual en Task 2.
3. Cuenta sin bucket Gemini (solo `3p-weekly`) ⇒ `--`, jamás un 0 % o un número del pool Claude/GPT. Test en Task 1.
4. Blob del keyring con prefijo `go-keyring-base64:` o JSON plano ⇒ ambos se aceptan; cualquier otra forma ⇒ "no signed in". Tests en Task 1.
5. La métrica nueva entra en las fases de degradación por ancho (es un `WidgetItem` más) y por defecto no ocupa lugar. Verificación visual en Task 4.

---

### Task 1: Modelo puro y slot de la métrica

**Files:**
- Create: `src/metrics/antigravity_usage.h`
- Create: `src/metrics/antigravity_usage_model.cpp`
- Modify: `src/metrics/metrics.h` (include, `Id`, `kCount`, `Snapshot`, `kDefaultConfig`)
- Create: `tests/antigravity_usage_test.cpp`
- Modify: `Makefile` (target `test-antigravity-usage`, lista `test:`, `.PHONY`)

**Interfaces:**
- Produces: `metrics::AntigravityCredential { std::string accessToken; std::string refreshToken; long long expiryUnixMs = 0; }`
- Produces: `metrics::AntigravityUsage { int weeklyPercent = -1; std::string resetsAt; bool ok = false; AiError error = AiError::NoToken; }`
- Produces: `bool DecodeKeyringStorage(const std::string& raw, std::string& json)`
- Produces: `bool ParseKeyringCredential(const std::string& json, AntigravityCredential& out)`
- Produces: `bool ParseRfc3339UtcMs(const std::string& iso, long long& out)`
- Produces: `bool CredentialNeedsRefresh(const AntigravityCredential& cred, long long nowUnixMs)`
- Produces: `std::string UrlEncodeForm(const std::string& value)`
- Produces: `std::string LoadCodeAssistProject(const std::string& json)`
- Produces: `bool ParseQuotaSummary(const std::string& json, AntigravityUsage& out)`
- Produces: `std::wstring FormatAntigravityUsage(const AntigravityUsage& usage)`
- Produces: `int AntigravitySeverity(const AntigravityUsage& usage)`
- Produces (declaración para tareas 2-3): `bool FetchAntigravityUsage(AntigravityUsage& out); bool AntigravitySnapshot(AntigravityUsage& out); void StartAntigravitySampler(); void StopAntigravitySampler();`
- Produces: `metrics::Id::AntigravityUsage` y `metrics::kCount == 10`; `Snapshot::ag`.

- [ ] **Step 1: Escribir el test que falla**

```cpp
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
```

- [ ] **Step 2: Registrar el target y verificar que falla**

En `Makefile`, agregar `test-antigravity-usage` a la lista de `test:` y a `.PHONY`, y el target:

```make
test-antigravity-usage:
	@mkdir -p build
	$(CXX) -std=c++17 -O2 -Wall -Wextra tests/antigravity_usage_test.cpp src/metrics/antigravity_usage_model.cpp -o build/antigravity_usage_test.exe
	./build/antigravity_usage_test.exe
```

Run: `make test-antigravity-usage`
Expected: FAIL de compilación, `antigravity_usage.h: No such file or directory`.

- [ ] **Step 3: Crear `src/metrics/antigravity_usage.h`**

Declarar exactamente las interfaces del bloque **Interfaces** de esta tarea, más los includes `<cstdint>`, `<string>`, `"ai_usage.h"`. `AntigravitySeverity`: 2 si `weeklyPercent >= 100`, 1 si `>= 80`, 0 si no o `!ok`. `FormatAntigravityUsage`: `L"--"` si `!ok`, si no `std::to_wstring(weeklyPercent) + L"%"`.

- [ ] **Step 4: Implementar `src/metrics/antigravity_usage_model.cpp`**

Sin `windows.h`. Seguir el estilo de escaneo de `src/metrics/ai_usage.cpp` (buscar clave, extraer string/número/objeto):

- `DecodeKeyringStorage`: si empieza con `go-keyring-base64:`, decodificar base64 estándar del resto; si falla, false; si no, copiar tal cual.
- `ParseKeyringCredential`: leer `token.access_token`, `token.refresh_token`, `token.expiry`; `accessToken` vacío ⇒ false. No imprimir nunca el JSON.
- `ParseRfc3339UtcMs`: aceptar `YYYY-MM-DDTHH:MM:SS[.frac]Z` con 1-7 dígitos de fracción (usar solo los 3 primeros); convertir con días desde civil a epoch. Cualquier otro formato ⇒ false.
- `CredentialNeedsRefresh`: `expiryUnixMs != 0 && expiryUnixMs <= nowUnixMs + 60000`.
- `UrlEncodeForm`: dejar `A-Z a-z 0-9 - . _ ~`; todo lo demás `%XX` mayúsculas (espacio ⇒ `%20`).
- `LoadCodeAssistProject`: `cloudaicompanionProject` como string, o `{id}`, o `{projectId}`; trim; vacío ⇒ `""`.
- `ParseQuotaSummary`: recorrer grupos y sus `buckets`; clasificar un bucket como Gemini si el `displayName` del grupo contiene `"Gemini"` (case-insensitive) o, sin nombre, si el `bucketId` contiene `"gemini"`. Es semanal si `window == "weekly"` o el id termina en `-weekly`. Un bucket semanal de un grupo cuyo nombre contiene `"Claude"` o `"GPT"` nunca es Gemini. Preferir `bucketId == "gemini-weekly"`. Sin bucket Gemini semanal ⇒ `out = {}`, `error = AiError::Parse`, false. `disabled == true` ⇒ 100. `remainingFraction` ausente ⇒ 100. Si no: `clamp(0, 100, lround((1 - f) * 100))`. `resetsAt` = `resetTime` crudo.

- [ ] **Step 5: Actualizar `src/metrics/metrics.h`**

```cpp
#include "antigravity_usage.h"

enum class Id : int { CpuUsage = 0, CpuTemp, RamUsage, GpuUsage, GpuTemp, Vram, SsdTemp, DiskSpace, OpenCodeUsage, AntigravityUsage };
inline constexpr int kCount = 10;

struct Snapshot {
    // ... campos existentes ...
    AiUsage ai;
    AntigravityUsage ag;
};

inline constexpr Config kDefaultConfig = { {
    Where::Bar, Where::Bar, Where::Bar, Where::Bar, Where::Bar, Where::Bar, Where::Hidden, Where::Bar, Where::Hidden, Where::Hidden
} };
```

- [ ] **Step 6: Correr el test y toda la suite**

Run: `make test-antigravity-usage` → PASS (`antigravity_usage_test: all passed`).
Run: `make test` → toda la suite verde (los tests existentes de `metrics_format` no cambian de comportamiento: `ParseConfig` tolera arrays cortos y deja el nuevo slot en el default).

- [ ] **Step 7: Commit**

```bash
git add src/metrics/antigravity_usage.h src/metrics/antigravity_usage_model.cpp src/metrics/metrics.h tests/antigravity_usage_test.cpp Makefile
git commit -m "feat: Antigravity weekly usage model (pure, tested)"
```

---

### Task 2: Credencial, API Cloud Code y diagnóstico `--ag-usage`

**Files:**
- Create: `src/metrics/antigravity_usage.cpp`
- Modify: `src/main.cpp` (flag `--ag-usage` y línea de ayuda)
- Test: ninguno nuevo; el modelo ya está cubierto en Task 1

**Interfaces:**
- Consumes: todo el modelo de Task 1.
- Produces: `bool FetchAntigravityUsage(AntigravityUsage& out)` — lee el keyring, refresca si hace falta, ejecuta la secuencia y llena `out`; nunca escribe en disco.

- [ ] **Step 1: Implementar la lectura de credencial**

En `src/metrics/antigravity_usage.cpp`:

```cpp
static bool ReadKeyringBlob(std::string& blob);  // CredReadW(L"gemini:antigravity", CRED_TYPE_GENERIC, 0, ...)
```

Copiar `CredentialBlob` a un `std::string`, llamar `CredFree`, y `SecureZeroMemory` del buffer nativo. Tratar el blob como UTF-8 (el JSON observado empieza con `{`); si está vacío ⇒ false. Pasar por `DecodeKeyringStorage` + `ParseKeyringCredential`. Vaciar el blob con `SecureZeroMemory` después de parsear.

- [ ] **Step 2: Implementar el POST JSON**

```cpp
static bool PostJson(const wchar_t* host, const wchar_t* path, const std::wstring& userAgent,
                     const std::wstring& bearer, const std::string& body,
                     int& status, std::string& response);
```

WinHTTP: `WinHttpOpen(L"Monitor/" WB_VERSION_WSTRING, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, ...)`, timeouts 5/5/10/10 s, `WINHTTP_FLAG_SECURE`, redirects `NEVER`, `Authorization: Bearer`, `Content-Type: application/json`, `Accept: */*`, `x-goog-api-client: gl-node/22.21.1`, y `User-Agent` propio vía `WinHttpAddRequestHeaders(..., WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE)`. Leer hasta 64 KB. Reportar `status` y, en error, solo status y longitud del cuerpo (nunca el cuerpo).

- [ ] **Step 3: Implementar `FetchAntigravityUsage`**

Secuencia exacta (validada en la spike):

1. `POST v1internal:loadCodeAssist` con UA `antigravity/1.20.5 windows/amd64 google-api-nodejs-client/10.3.0` y body:
```json
{"mode":"FULL_ELIGIBILITY_CHECK","metadata":{"ideName":"antigravity","ideType":"ANTIGRAVITY","ideVersion":"1.20.5","pluginVersion":"monitor","platform":"WINDOWS_AMD64","updateChannel":"stable","pluginType":"GEMINI"}}
```
2. `project = LoadCodeAssistProject(response)`; vacío ⇒ `AiError::Parse`, false.
3. `POST v1internal:fetchAvailableModels` con UA `antigravity/1.20.5 windows/amd64` y body `{"project":"<project>"}`; descartar la respuesta (sin esta llamada la cuota vuelve vacía).
4. `POST v1internal:retrieveUserQuotaSummary` con UA `antigravity/cli/1.4.10 windows/amd64` y el mismo body; `ParseQuotaSummary`.

Refresh: si `CredentialNeedsRefresh(cred, nowMs)` y hay `refreshToken`, `POST https://oauth2.googleapis.com/token` con `Content-Type: application/x-www-form-urlencoded` y body `client_id=__GOOGLE_OAUTH_CLIENT_ID__&client_secret=__GOOGLE_OAUTH_CLIENT_SECRET__&refresh_token=<UrlEncodeForm(rt)>&grant_type=refresh_token`. 400/401 ⇒ `AiError::Unauthorized`; otro no-200 ⇒ `Network`. El access token nuevo se usa y se descarta (cero en memoria).

Mapeo de estados: sin credencial ⇒ `NoToken`; 401 ⇒ `Unauthorized`; 403 ⇒ `Forbidden`; 429 ⇒ `RateLimited`; JSON inválido ⇒ `Parse`; resto ⇒ `Network`.

Agregar un comentario de una línea: `shortcut: versiones de User-Agent fijadas a las de referencia; Google devuelve solo el pool 3p con otras, revisar cuando falle`.

- [ ] **Step 4: Cablear `--ag-usage`**

En `wWinMain`, junto a `--metrics-dump`:
```cpp
if (cmdLine && wcsstr(cmdLine, L"--ag-usage")) {
    metrics::AntigravityUsage u;
    metrics::FetchAntigravityUsage(u);
    // Consola como --metrics-dump; escribir una línea:
    // ok:     "antigravity weekly=<N>% reset=<resetsAt>\r\n"
    // error:  "antigravity error=<nombre del error>\r\n"
    return 0;
}
```
Agregar `--ag-usage  Print the Antigravity weekly usage and exit\n` al texto de `--help`.

- [ ] **Step 5: Compilar y verificar contra la cuenta real**

Run: `build.bat 1.1.9 dev` (o `make` desde MSYS2).
Run desde una consola: `Monitor.exe --ag-usage`
Expected: `antigravity weekly=28% reset=2026-12-13T20:23:23Z` (±1 % si la cuota se movió). Sin ningún token en la salida.
Run: `make test` → verde.

- [ ] **Step 6: Commit**

```bash
git add src/metrics/antigravity_usage.cpp src/main.cpp
git commit -m "feat: read Antigravity quota from the local credential"
```

---

### Task 3: Hilo de refresco y snapshot

**Files:**
- Modify: `src/metrics/antigravity_usage.cpp` (worker y ciclo de vida)
- Modify: `src/metrics/metrics_sampler.cpp` (`TakeSnapshot`, `MetricsWorker`)

**Interfaces:**
- Produces: `bool AntigravitySnapshot(AntigravityUsage& out)`, `void StartAntigravitySampler()`, `void StopAntigravitySampler()`.
- Consumes: `FetchAntigravityUsage`, `Snapshot::ag`, `Id::AntigravityUsage`.

- [ ] **Step 1: Implementar el worker**

Mismo patrón que `AiWorker` en `opencode_usage.cpp`: hilo con prioridad `BELOW_NORMAL`, `SRWLOCK` + cache, evento de despertar, `std::atomic<HINTERNET>` para abortar el request en curso, intervalo `5 * 60 * 1000`. Sin lógica de halt: si falla, reintenta al siguiente ciclo. `StopAntigravitySampler` cierra el request activo, señaliza el evento y hace join antes de cerrar handles.

- [ ] **Step 2: Llenar el snapshot**

En `TakeSnapshot`, después del bloque de OpenCode:
```cpp
AntigravityUsage ag{};
if (AntigravitySnapshot(ag)) {
    out.ag = ag;
    out.ok[static_cast<int>(Id::AntigravityUsage)] = ag.ok;
    out.val[static_cast<int>(Id::AntigravityUsage)] = ag.ok ? ag.weeklyPercent : 0.0;
}
```

En `MetricsWorker`: `StartAntigravitySampler();` después de `StartAiSampler();` y `StopAntigravitySampler();` antes de `StopAiSampler();`.

- [ ] **Step 3: Verificar ciclo de vida**

Run: `make` → compila.
Run: `Monitor.exe` y a los segundos `Monitor.exe --quit`.
Expected: arranca y sale sin colgarse (el join del hilo no bloquea el cierre). Repetir dos veces.

- [ ] **Step 4: Commit**

```bash
git add src/metrics/antigravity_usage.cpp src/metrics/metrics_sampler.cpp
git commit -m "feat: refresh Antigravity usage on its own cancellable thread"
```

---

### Task 4: UI — franja, bandeja, tooltip y menú

**Files:**
- Modify: `src/main.cpp`

**Interfaces:**
- Consumes: `g_metricSnap.ag`, `FormatAntigravityUsage`, `AntigravitySeverity`, `g_openCodeColors`.
- Produces: entrada en `kMetrics` y ramas `isAg` en `UpdateWidget` y `ApplyMetricTray`.

- [ ] **Step 1: Agregar la métrica a la tabla**

```cpp
{ metrics::Id::AntigravityUsage, 0xE945, L"Antigravity usage", L"AG", L"AGY" },
```

- [ ] **Step 2: Tooltip y errores**

```cpp
const wchar_t* AntigravityErrorReason(metrics::AiError err);
// NoToken: "Antigravity is not signed in (run agy once)"
// Unauthorized: "Antigravity credential expired (run agy again)"
// Forbidden: "This Google account cannot use Antigravity"
// RateLimited: "Google is rate limiting requests"
// Parse: "Could not read Antigravity usage"
// default: "Could not reach Google"

std::wstring AntigravityTip(const metrics::AntigravityUsage& ag);
// !ok: T(L"Antigravity usage") + ": " + T(error)
// ok:  T(L"Antigravity usage") + "\n" + T(L"Weekly") + ": " + FormatPercent(ag.weeklyPercent, true)
//      + " (" + TF(L"resets {time}", {{L"time", FormatAiReset(ag.resetsAt)}}) + ")" si hay reset
```

- [ ] **Step 3: `UpdateWidget`**

Agregar `const bool isAg = m.id == metrics::Id::AntigravityUsage;` y usarlo antes que las ramas existentes:

- `valText`: `isAg ? metrics::FormatAntigravityUsage(g_metricSnap.ag) : ...`
- `sev`: `isAg ? (g_openCodeColors ? metrics::AntigravitySeverity(g_metricSnap.ag) : 0) : ...`
- `tip`: `isAg ? AntigravityTip(g_metricSnap.ag) : ...`
- `it.openCodeLogo = isOc;` (para AG queda `false`; se dibuja el glifo).

- [ ] **Step 4: `ApplyMetricTray`**

Mismas tres ramas. `isAi` sigue siendo solo OpenCode (logo e icono propio); AG cae en el camino normal de icono de texto con `val = weeklyPercent` y `tip = AntigravityTip`. Clamp del tooltip a 120 caracteres como los demás.

- [ ] **Step 5: Verificación visual**

Run: `build.bat 1.1.9 dev`, ejecutar Monitor.
En el menú: **System metrics → Antigravity usage → Taskbar**.
Expected: aparece `AG 28%` (o el valor actual); tooltip con "Weekly" y reset; sin logo de OpenCode.
Cambiar a **Notification area** y volver; comparar con `agy` `/usage` (diferencia ≤ 1 %).
Dejar la métrica en **Hidden** al terminar la prueba.

- [ ] **Step 6: Commit**

```bash
git add src/main.cpp
git commit -m "feat: Antigravity weekly usage in the strip, tray and tooltip"
```

---

### Task 5: Traducciones, docs y cierre

**Files:**
- Modify: `lang/es.txt`
- Modify: `lang/_template.txt`
- Modify: `README.md`
- Modify: `docs/monitor-spec.md`

- [ ] **Step 1: Traducciones**

En `lang/_template.txt` (valores vacíos) y `lang/es.txt`:
```
Antigravity usage = Uso de Antigravity
Antigravity is not signed in (run agy once) = Antigravity no tiene sesión iniciada (ejecutá agy una vez)
Antigravity credential expired (run agy again) = La credencial de Antigravity venció (ejecutá agy de nuevo)
This Google account cannot use Antigravity = Esta cuenta de Google no puede usar Antigravity
Could not read Antigravity usage = No se pudo leer el uso de Antigravity
Could not reach Google = No se pudo conectar con Google
Google is rate limiting requests = Google está limitando las peticiones
```

- [ ] **Step 2: README**

- Cambiar "Nueve métricas" por "Diez métricas".
- Agregar a la lista: "uso semanal de Antigravity (Google AI Pro), leído de la sesión local del CLI `agy`; nunca se escribe ni se envía excepto a la API de Google".
- En "Opciones de diagnóstico": agregar `--ag-usage`.

- [ ] **Step 3: Spec**

En `docs/monitor-spec.md`: agregar la métrica a la lista de métricas del sistema y actualizar la línea de Etapa 6 que menciona "soporte Gemini" para reflejar que el semanal de Antigravity ya está implementado (5 h y pool Claude/GPT siguen fuera).

- [ ] **Step 4: Verificación final**

Run: `make test` → verde.
Run: `build.bat 1.1.9 dev` → `Monitor.exe` generado.
Run: `Monitor.exe --ag-usage` → línea con porcentaje y reset.
Run: `git status --short` → solo los archivos de este plan.

- [ ] **Step 5: Commit**

```bash
git add lang/es.txt lang/_template.txt README.md docs/monitor-spec.md
git commit -m "docs: Antigravity weekly usage in README, spec and Spanish strings"
```

---

## Self-review

- Cobertura del spec: métrica, lectura de credencial, refresh en memoria, secuencia HTTP, parseo por grupo/ventana, errores, default oculto, i18n y docs quedan en tareas 1-5.
- Tipos consistentes: `AntigravityUsage`, `AntigravityCredential` y las firmas aparecen iguales en todas las tareas.
- Sin tests para red/keyring (dependen de la máquina); cubiertos por el diagnóstico `--ag-usage` y la verificación visual.
- Proporción: pasos con firmas y asserts; los cuerpos quedan para el implementador.