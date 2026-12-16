# Fase 1 — Fundación y uso de IA (macOS) — Plan de implementación

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Producir `Monitor.app` nativa para Apple Silicon con item de barra de menú, i18n, Keychain, y uso de OpenCode Go y Antigravity (Gemini y Claude/GPT).

**Architecture:** Capa ObjC++/AppKit en `src/macos/` sobre el núcleo C++ existente. Un `NSStatusItem` muestra un título compacto; el menú muestra el detalle. La red corre en colas de fondo; la UI solo en el hilo principal.

**Tech Stack:** C++17, Objective-C++ con ARC, AppKit, Foundation, Security, ServiceManagement, UserNotifications, NSURLSession, clang, Make.

**Spec:** `docs/superpowers/specs/2026-12-11-macos-port-design.md`

## Global Constraints

- macOS 13 o superior; compilar nativo arm64 (sin `-arch` forzado; el Mac del usuario es arm64).
- Cero dependencias nuevas. Solo frameworks del sistema.
- No modificar `src/main.cpp`, `src/widget.*`, `src/hid.cpp`, `src/metrics/metrics_sampler.cpp`, `src/i18n.cpp`, `src/linux/` ni `linux/`.
- El build de Windows debe seguir compilando y pasando `make test` sin cambios.
- Bundle id: `com.github.ignaciorevainera.Monitor`.
- Secretos solo en Keychain. Nunca imprimir tokens ni cuerpos de respuesta con credenciales.
- Hosts permitidos: `opencode.ai`, `oauth2.googleapis.com`, `daily-cloudcode-pa.googleapis.com`. Sin redirects. Timeout máximo 20 s.
- Toda la UI en el hilo principal; HTTP y cualquier lectura de disco lenta en una cola de fondo.
- Textos visibles con `T()`/`TF()`; español e inglés en `lang/`.

## Review Focus

1. Un token nunca aparece en `NSLog`, en un `NSString` persistente ni en un error mostrado al usuario.
2. Un `401`/depuración de Antigravity muestra `NoToken`/error, no un crash ni un token vacío usado como Bearer.
3. La app sigue respondiendo mientras `Refresh now` espera la red; ningún `dispatch_semaphore_wait` corre en el hilo principal.
4. Un redirect HTTP se rechaza (no se sigue) y un cuerpo mayor de 64 KiB se corta.
5. Si el item de inicio falla fuera de `/Applications`, el menú lo explica y no guarda el estado como activado.

---

### Task 1: Build, bundle y barra de menú mínima

**Files:**
- Create: `build-macos.sh`
- Create: `macos/Makefile.macos`
- Create: `macos/Info.plist`
- Create: `scripts/generate-version.sh`
- Create: `src/macos/main_macos.mm`
- Modify: `src/metrics/opencode_token.h` (incluir `platform_compat.h` en vez de `windows.h`)
- Modify: `src/metrics/metrics.h` (guard `#ifdef _WIN32` para `MetricsWorker`)

**Interfaces:**
- Produce: `build/macos/Monitor.app/Contents/MacOS/Monitor`
- Produce: `./build-macos.sh`, `./build-macos.sh test`, `./build-macos.sh clean`
- Produce: `build/version.h` con `WB_VERSION_MAJOR`, `WB_VERSION_MINOR`, `WB_VERSION_PATCH`, `WB_VERSION_STRING`, `WB_VERSION_WSTRING`, `WB_BUILD_CHANNEL`, `WB_OFFICIAL_RELEASE`.

Antes de compilar, ajustar los headers compartidos: `src/metrics/opencode_token.h` incluye `platform_compat.h` en vez de `windows.h`, y `src/metrics/metrics.h` envuelve `unsigned long __stdcall MetricsWorker(void* unused);` en `#ifdef _WIN32` (en arm64 `__stdcall` no aplica).

- [ ] **Step 1: Escribir el generador de versión**

`scripts/generate-version.sh <version> <dev|test|stable>` valida `MAJOR.MINOR.PATCH` con `grep -E`, escribe `build/version.h` solo si cambió, y usa exactamente las mismas macros que `scripts/generate-version.ps1`.

Verificación: `sh scripts/generate-version.sh 0.0.0 dev && grep WB_VERSION_STRING build/version.h`.

- [ ] **Step 2: Escribir el Makefile y el script de build**

`macos/Makefile.macos` define:

```make
CXX ?= clang++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wno-missing-field-initializers -mmacosx-version-min=13.0
OBJCXXFLAGS := $(CXXFLAGS) -fobjc-arc
VERSION ?= 0.0.0
CHANNEL ?= dev
TARGET := build/macos/Monitor.app/Contents/MacOS/Monitor
```

Reglas: `all` compila `Monitor`, copia `macos/Info.plist` sustituyendo `@VERSION@` y copia `lang/*.txt` a `Contents/Resources/lang/`. `test` compila y corre los tests portables listados abajo. `clean` borra `build/macos`.

Tests portables del target `test`: `ai_usage_test`, `antigravity_usage_test`, `metrics_test`, `history_model_test`, `runtime_estimate_test`, `alert_rules_test`, `labels_test`, `brands_test`, `device_aliases_test`, `json_output_test`. Compilar con `clang++ -std=c++17 -O2 -Wall -Wextra`.

`build-macos.sh` solo hace `cd "$(dirname "$0")" && exec make -f macos/Makefile.macos "$@"`.

- [ ] **Step 3: Escribir `Info.plist`**

Claves exactas: `CFBundleExecutable=Monitor`, `CFBundleIdentifier=com.github.ignaciorevainera.Monitor`, `CFBundleName=Monitor`, `CFBundleDisplayName=Monitor`, `CFBundlePackageType=APPL`, `CFBundleShortVersionString=@VERSION@`, `CFBundleVersion=@VERSION@`, `LSMinimumSystemVersion=13.0`, `LSUIElement=true`, `NSHighResolutionCapable=true`, `NSBluetoothAlwaysUsageDescription=Monitor reads battery levels from your Bluetooth devices.`

- [ ] **Step 4: Escribir `main_macos.mm` mínimo**

`int main(int argc, char** argv)` crea `NSApplication`, un `AppDelegate`, un `NSStatusItem` de longitud variable con título `Monitor`, y un menú con `Salir` (`terminate:`). `applicationDidFinishLaunching:` activa la app con `[NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory]`.

- [ ] **Step 5: Verificar**

Run: `./build-macos.sh`
Expected: compila sin errores y produce el bundle.

Run: `open build/macos/Monitor.app`
Expected: aparece `Monitor` en la barra de menú; `Salir` cierra la app.

Run: `./build-macos.sh test`
Expected: todos los tests portables pasan.

- [ ] **Step 6: Commit**

```bash
git add build-macos.sh macos src/macos/main_macos.mm scripts/generate-version.sh src/metrics/opencode_token.h src/metrics/metrics.h
git commit -m "feat(macos): scaffold app bundle and menu bar shell"
```

---

### Task 2: Token de OpenCode en Keychain

**Files:**
- Create: `src/macos/opencode_token_macos.mm`
- Create: `tests/macos_keychain_test.cpp`
- Modify: `macos/Makefile.macos` (test)

**Interfaces:**
- Consume: `src/metrics/opencode_token.h`
- Produce: `bool SaveOpenCodeToken(const std::wstring& token)`, `bool LoadOpenCodeToken(std::wstring& token)`, `bool HasOpenCodeToken()`, `void ClearOpenCodeToken()`.

- [ ] **Step 1: Escribir el test**

```cpp
int main() {
    std::wstring token = L"test-token-123";
    if (!SaveOpenCodeToken(token)) {
        printf("keychain unavailable, skipped\n");
        return 0;
    }
    assert(HasOpenCodeToken());
    std::wstring loaded;
    assert(LoadOpenCodeToken(loaded) && loaded == token);
    ClearOpenCodeToken();
    assert(!HasOpenCodeToken());
    puts("ok");
}
```

- [ ] **Step 2: Ver que falla**

Run: `./build-macos.sh test`
Expected: falla al enlazar `SaveOpenCodeToken`.

- [ ] **Step 3: Implementar**

Servicio `com.github.ignaciorevainera.Monitor.opencode`, cuenta `token`. Guardar los bytes UTF-8 del `std::wstring`. Usar `SecItemAdd`; ante `errSecDuplicateItem`, `SecItemUpdate`. Leer con `kSecReturnData`. Borrar las copias temporales con `memset`/intercambio y `std::string().swap`.

- [ ] **Step 4: Verificar**

Run: `./build-macos.sh test`
Expected: `ok` (o `keychain unavailable, skipped` en un entorno sin login keychain).

- [ ] **Step 5: Commit**

```bash
git add src/macos/opencode_token_macos.mm tests/macos_keychain_test.cpp macos/Makefile.macos
git commit -m "feat(macos): store OpenCode token in Keychain"
```

---

### Task 3: Ajustes, rutas y login item

**Files:**
- Create: `src/macos/settings_macos.h`
- Create: `src/macos/settings_macos.mm`

**Interfaces:**
- Produce: `namespace macsettings` con:
  `bool LoadBool(const char* key, bool fallback);`
  `void SaveBool(const char* key, bool value);`
  `int LoadInt(const char* key, int fallback);`
  `void SaveInt(const char* key, int value);`
  `std::string LoadString(const char* key, const char* fallback);`
  `void SaveString(const char* key, const std::string& value);`
  `std::wstring DataDir();`
  `void OpenDataDir();`
  `bool LoginItemEnabled();`
  `bool SetLoginItem(bool enabled);`

- [ ] **Step 1: Implementar**

`NSUserDefaults standardUserDefaults`. `DataDir()` = `~/Library/Application Support/Monitor`, creado con `createDirectoryAtPath:withIntermediateDirectories:YES`. `SetLoginItem` usa `SMAppService.mainApp` (`registerAndReturnError:`/`unregisterAndReturnError:`) y devuelve `false` si lanza. `LoginItemEnabled` compara `SMAppService.mainApp.status == SMAppServiceStatusEnabled`.

- [ ] **Step 2: Verificar compilación**

Run: `./build-macos.sh`
Expected: compila.

- [ ] **Step 3: Commit**

```bash
git add src/macos/settings_macos.h src/macos/settings_macos.mm
git commit -m "feat(macos): add settings, data dir and login item helper"
```

---

### Task 4: Cliente HTTP síncrono

**Files:**
- Create: `src/macos/http_macos.h`
- Create: `src/macos/http_macos.mm`

**Interfaces:**
- Produce:

```cpp
namespace machttp {
struct Request {
    std::string url;
    std::string method = "GET";
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;
    int timeoutSeconds = 15;
};
struct Response {
    long status = 0;
    std::string body;
    bool ok = false;
};
bool Send(const Request& request, Response& response);
}
```

- [ ] **Step 1: Implementar**

`NSURLSessionConfiguration.ephemeralSessionConfiguration`; `HTTPShouldSetCookies=NO`, `URLCache=nil`, `timeoutIntervalForRequest=timeoutSeconds`, `timeoutIntervalForResource=timeoutSeconds + 5`. Un delegado de sesión implementa `URLSession:task:willPerformHTTPRedirection:newRequest:completionHandler:` y llama `completionHandler(nil)`. La petición se espera con `dispatch_semaphore_wait` (nunca en el hilo principal). El cuerpo se corta a 64 KiB. Cualquier error de red deja `ok=false`, `status=0`, `body` vacío.

- [ ] **Step 2: Verificar compilación**

Run: `./build-macos.sh`
Expected: compila con `-fobjc-arc`.

- [ ] **Step 3: Commit**

```bash
git add src/macos/http_macos.h src/macos/http_macos.mm
git commit -m "feat(macos): add no-redirect HTTP client"
```

---

### Task 5: OpenCode Go — fetch y título de la barra

**Files:**
- Create: `src/macos/opencode_usage_macos.cpp`
- Modify: `src/macos/main_macos.mm`

**Interfaces:**
- Consume: `machttp::Send`, `SaveOpenCodeToken/LoadOpenCodeToken`, `macsettings`
- Produce: `bool IsValidOpenCodeToken(const std::wstring& token)`
- Produce: `bool FetchOpenCodeUsage(const std::wstring& token, AiUsage& out)`
- Ajustes: `AiShow.OpenCode` (bool, default `true`), `AiDisplay.OpenCode` (int, default `0` = `AiDisplay::All`).

- [ ] **Step 1: Implementar el fetch**

Puerto de `src/metrics/opencode_usage.cpp`, sin WinHTTP: GET `https://opencode.ai/inference/go/v1/usage`, headers `Authorization: Bearer <token>` y `User-Agent: Monitor/<WB_VERSION_STRING>`. Cuerpo máximo 16 KiB. `200` → `ParseAiUsage`; `401` → `Unauthorized`; `403` → `Forbidden`; `429` → `RateLimited`; resto `Network`. `IsValidOpenCodeToken` replica el filtro ASCII imprimible.

- [ ] **Step 2: Conectar la UI**

`AppDelegate` guarda `AiUsage openCode_` y `BOOL refreshing_`. `refreshAi` sale si `refreshing_`; si no, en `dispatch_get_global_queue(QOS_CLASS_UTILITY, 0)` carga el token, llama `FetchOpenCodeUsage`, y en el main thread actualiza el título y el menú. El título se compone con `FormatAiUsage(openCode_, display)` y prefijo `OC `, unido con dos espacios a los demás proveedores visibles. Sin proveedores, el item usa `NSImageNameStatusAvailable` como imagen plantilla.

Timer: `NSTimer scheduledTimerWithTimeInterval:300` y `Refresh now` en el menú.

- [ ] **Step 3: Verificar**

Run: `./build-macos.sh && ./build/macos/Monitor.app/Contents/MacOS/Monitor --help`
Expected: compila y lista las opciones.

En la app: `OpenCode Go → Establecer clave API…` guarda el token y `Refresh now` muestra un porcentaje o `--` (nunca un crash).

- [ ] **Step 4: Commit**

```bash
git add src/macos/opencode_usage_macos.cpp src/macos/main_macos.mm
git commit -m "feat(macos): show OpenCode Go usage in the menu bar"
```

---

### Task 6: Antigravity Gemini y Claude/GPT

**Files:**
- Create: `src/macos/antigravity_usage_macos.mm`
- Modify: `src/macos/main_macos.mm`

**Interfaces:**
- Consume: `metrics::DecodeKeyringStorage`, `metrics::ParseKeyringCredential`, `metrics::ParseAntigravityQuota`, `metrics::LoadCodeAssistProject`, `metrics::UrlEncodeForm`, `machttp::Send`.
- Produce: `bool FetchAntigravityUsage(AiUsage& gemini, AiUsage& claudeGpt);`
- Ajustes: `AiShow.Gemini`, `AiShow.Claude` (bool, default `true`), `AiDisplay.Gemini`, `AiDisplay.Claude` (int, default `0`).

- [ ] **Step 1: Leer la credencial de Keychain**

Buscar `kSecClassGenericPassword` con `kSecAttrService` = `gemini:antigravity`, `kSecMatchLimitOne`, sin filtro de cuenta. Devolver el `kSecValueData`. Decodificar con `DecodeKeyringStorage` (tolera el prefijo `go-keyring-base64:`) y `ParseKeyringCredential`.

- [ ] **Step 2: Implementar el fetch**

Puerto de `src/metrics/antigravity_usage.cpp`:
- Si `CredentialNeedsRefresh(cred, now)` y hay refresh token, POST `https://oauth2.googleapis.com/token` con el mismo `client_id`, `client_secret`, `grant_type=refresh_token`.
- POST `https://daily-cloudcode-pa.googleapis.com/v1internal:loadCodeAssist`, `:fetchAvailableModels` y `:retrieveUserQuotaSummary` con los mismos cuerpos, pero `platform: MACOS_ARM64` y user agents `antigravity/1.20.5 darwin/arm64` y `antigravity/cli/1.4.10 darwin/arm64`.
- `ParseAntigravityQuota` llena `gemini` y `claudeGpt`.
- Cero los `std::string`/`std::wstring` que contienen tokens al salir.

- [ ] **Step 3: Conectar la UI**

Dos submenús: `Antigravity Gemini` y `Antigravity Claude/GPT`, cada uno con selector de ventana (`Todas`, `5 h`, `Semanal`, `Mensual`) y valor actual. En el título: `AG ` + formato y `CL ` + formato, solo si el proveedor está visible y `ok`.

- [ ] **Step 4: Verificar**

Run: `./build-macos.sh`
Expected: compila.

En el Mac: sin credencial, ambos submenús muestran `Sin credencial`; con Antigravity instalado, muestran porcentajes. Nunca se imprime el token.

- [ ] **Step 5: Commit**

```bash
git add src/macos/antigravity_usage_macos.mm src/macos/main_macos.mm
git commit -m "feat(macos): read Antigravity usage from Keychain and Google APIs"
```

---

### Task 7: i18n macOS

**Files:**
- Create: `src/macos/i18n_macos.mm`
- Modify: `macos/Makefile.macos` (copiar `lang/*.txt` a `Contents/Resources/lang/`)

**Interfaces:**
- Consume: `src/i18n.h`
- Produce: las definiciones de `i18n::Init`, `Available`, `Choice`, `SetChoice`, `Rtl`, `OpenUserFolder`, `T(const wchar_t*)`, `T(const std::wstring&)`, `TF`.

- [ ] **Step 1: Implementar**

Misma semántica que `src/i18n.cpp`:
- directorio integrado: `[[NSBundle mainBundle] resourcePath]/lang`;
- directorio de usuario: `macsettings::DataDir()/lang`;
- elección guardada en `NSUserDefaults` clave `Language` (`""` = automático);
- automático: `[[NSLocale preferredLanguages] firstObject]`, normalizado a minúsculas, con el mapeo `zh-*` a `zh-tw`/`zh-cn`, base `es-AR` → `es`, etc.;
- `OpenUserFolder` crea el directorio y copia `_template.txt` del bundle;
- `T`/`TF` idénticos a Windows.

- [ ] **Step 2: Verificar**

Run: `./build-macos.sh`
Expected: compila.

En la app: cambiar `Idioma → Español` cambia `Salir`, `Actualizar ahora` y los títulos de proveedores. `Idioma → Automático` vuelve al idioma del sistema.

- [ ] **Step 3: Commit**

```bash
git add src/macos/i18n_macos.mm macos/Makefile.macos
git commit -m "feat(macos): load built-in and user language files"
```

---

### Task 8: Menú completo, login item, notificaciones y CLI

**Files:**
- Modify: `src/macos/main_macos.mm`

**Interfaces:**
- CLI: `--help`, `--version`, `--ai`, `--quit`.
- Notificación distribuida: `com.github.ignaciorevainera.Monitor.quit`.
- Ajustes: `Language`, `AiShow.OpenCode`, `AiShow.Gemini`, `AiShow.Claude`, `AiDisplay.*`.

- [ ] **Step 1: Construir el menú**

Orden exacto:
1. `OpenCode Go: <valor>` (submenú: ventana, `Establecer clave API…`, `Actualizar ahora`).
2. `Antigravity Gemini: <valor>` (submenú: ventana).
3. `Antigravity Claude/GPT: <valor>` (submenú: ventana).
4. Separador.
5. `Mostrar en la barra`: toggles OpenCode / Gemini / Claude.
6. `Idioma` (Automático + `i18n::Available()`).
7. `Iniciar al arrancar` (checkbox).
8. `Acerca de Monitor` (versión `appversion::text`).
9. `Salir`.

`Establecer clave API…` abre un `NSAlert` con `NSSecureTextField`; valida con `IsValidOpenCodeToken`, guarda con `SaveOpenCodeToken` y refresca. Si el login item falla, muestra `NSAlert` con el texto: mover la app a `/Applications`.

- [ ] **Step 2: Notificaciones de uso**

Cuando `AiSeverity(ai) >= 2`, y no se avisó para ese proveedor en la sesión, pedir autorización con `UNUserNotificationCenter requestAuthorizationWithOptions:UNAuthorizationOptionAlert` y enviar `UNMutableNotificationContent` con título `Monitor` y cuerpo `<proveedor>: <porcentaje>%`. No notificar si la app está en primer plano (`NSApp.isActive`).

- [ ] **Step 3: CLI**

`--ai` imprime una línea por proveedor con `name: <FormatAiUsage>` o `name: <error>`, sin tokens. `--quit` publica la notificación distribuida y retorna 0; `applicationDidFinishLaunching:` registra un observador que llama `[NSApp terminate:nil]`. `--version` imprime `appversion::text`.

- [ ] **Step 4: Verificar**

Run: `./build/macos/Monitor.app/Contents/MacOS/Monitor --ai`
Expected: imprime `OpenCode Go: ...`, `Antigravity Gemini: ...`, `Antigravity Claude/GPT: ...`.

Run: `./build/macos/Monitor.app/Contents/MacOS/Monitor --quit`
Expected: termina la instancia abierta y retorna 0.

- [ ] **Step 5: Commit**

```bash
git add src/macos/main_macos.mm
git commit -m "feat(macos): complete menu, login item, alerts and CLI"
```

---

### Task 9: CI de macOS

**Files:**
- Create: `.github/workflows/macos.yml`

- [ ] **Step 1: Escribir el workflow**

`runs-on: macos-14`; pasos: checkout (pin `11d5960a326750d5838078e36cf38b85af677262`), `./build-macos.sh`, `./build-macos.sh test`, `ditto -c -k --sequesterRsrc --keepParent build/macos/Monitor.app build/macos/Monitor.zip`, upload-artifact (pin `ea165f8d65b6e75b540449e92b4886f43607fa02`). Permisos `contents: read`.

- [ ] **Step 2: Verificar**

Push a una rama y comprobar que el workflow termina verde. Si el runner es x86_64, el build nativo compila para esa arquitectura; el artifact arm64 se produce en el Mac del usuario o en un runner arm64.

- [ ] **Step 3: Commit**

```bash
git add .github/workflows/macos.yml
git commit -m "ci(macos): build and test the app on macOS runners"
```

---

## Self-review

- Cobertura del spec: fundación, bundle, i18n, Keychain, HTTP, OpenCode, Antigravity, login item, notificaciones, CLI y CI. Las métricas y dispositivos quedan para la fase 2.
- Los nombres de funciones coinciden con los headers existentes (`opencode_token.h`, `opencode_usage.h`, `antigravity_usage.h`, `i18n.h`).
- No hay tareas que dependan de archivos de fases posteriores.
