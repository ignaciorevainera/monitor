# Monitor para macOS (Apple Silicon) — Diseño

Estado: borrador, 2026-12-11.

## Contexto

Monitor es hoy una app Windows-only: widget sobre la taskbar, bandeja, HID por Win32, métricas por PDH/WMI/IOCTL y actualizador Inno. El objetivo es una versión nativa para el MacBook Air M5 del autor, con la mayor paridad posible: baterías inalámbricas, métricas del sistema y uso de IA.

El puerto Linux ya fijó el patrón: núcleo y drivers portables en `src/`, capa de plataforma aislada en `src/linux/` y `linux/`, y un build que nunca compila los archivos de la otra plataforma. macOS sigue el mismo molde: `src/macos/` y `macos/`.

## Objetivo

Una app de barra de menú (`NSStatusItem`), sin icono en el Dock, sin admin, que muestre:

- baterías de dispositivos HID (los mismos drivers de `src/drivers/`);
- baterías Bluetooth: perfil del sistema (AirPods, Magic Mouse/Keyboard, auriculares), Galaxy Buds y Nothing/CMF;
- métricas: CPU %, RAM %, espacio libre, temperatura del SoC (best-effort) y uso de GPU (best-effort);
- uso de OpenCode Go y Antigravity Gemini / Claude-GPT;
- historial local de 30 días, alertas, i18n español/inglés e inicio al arrancar.

Todo local. La única red es la API de OpenCode y las APIs de Google que ya usa Antigravity.

## No objetivos

- App Store, sandbox o firma notarizada. La primera distribución es ad-hoc con instrucciones de Gatekeeper.
- Auto-update silencioso: sin Developer ID no hay forma segura de reemplazar la app. Se avisa y se abre la página de la release.
- Phone Link, XInput, HeadsetControl y los drivers que dependen de SetupAPI, WinUSB o puertos serie de Windows.
- Fast Pair con baterías separadas: CoreBluetooth no expone la dirección Bluetooth pública y el anuncio de batería no lleva el modelo, así que no se puede correlacionar con el dispositivo emparejado. `system_profiler` cubre el nivel principal cuando macOS lo conoce.
- Temperatura de GPU, VRAM y temperatura de SSD: no hay una fuente estable y pública en Apple Silicon. Quedan ocultas.
- Binario universal. Primero arm64; Intel queda para después.

## Restricciones

- C++17 + Objective-C++ con ARC y AppKit. macOS 13+.
- Cero dependencias externas: solo frameworks del sistema (Cocoa, Foundation, IOKit, Security, ServiceManagement, UserNotifications, IOBluetooth).
- El build de Windows no cambia: no se tocan `src/main.cpp`, `src/widget.*`, `src/hid.cpp`, `src/metrics/metrics_sampler.cpp` ni `src/i18n.cpp`.
- Secretos solo en Keychain; nunca se imprimen ni se escriben en disco.
- Toda la UI en el hilo principal; HID, HTTP, `system_profiler` y métricas en hilos de fondo.
- Los tests existentes de lógica pura deben correr también en macOS.

## Decisiones

| # | Decisión |
|---|---|
| D1 | Capa nativa C++/ObjC++ en `src/macos/`, build en `macos/Makefile.macos` + `build-macos.sh`. Nada de Swift: se reutiliza el núcleo C++ sin puentes. |
| D2 | Un solo `NSStatusItem` con título compacto; el detalle vive en el menú. No se crean 11 iconos de barra. |
| D3 | Sin admin ni helpers elevados. Temperatura por sensores IOHID a nivel usuario; si no está disponible, la métrica se oculta. |
| D4 | Secretos: token de OpenCode y credencial de Antigravity en Keychain (`kSecClassGenericPassword`). |
| D5 | Bluetooth genérico: `system_profiler SPBluetoothDataType -json` en un hilo de fondo, con caché de 5 minutos. Cubre AirPods (L/R/case), Magic devices y auriculares que macOS conoce. |
| D6 | Galaxy Buds y Nothing/CMF: RFCOMM con `IOBluetooth`, reutilizando `galaxy_buds_protocol.h` y `nothing_ear_protocol.h`. |
| D7 | Sin CoreBluetooth para anuncios. Evita el permiso de Bluetooth, la falta de dirección pública y los parsers BLE de Windows. |
| D8 | Frecuencias: métricas 5 s, dispositivos 60 s, IA 5 min, Bluetooth 5 min. `Refresh now` fuerza todo. |
| D9 | Distribución: `.app` ad-hoc, zip con SHA-256 y GitHub Actions `macos-14`. Sin instalador. |
| D10 | Actualización: consultar la última release, comparar versión y abrir la página. No descargar ni ejecutar nada. |

## Arquitectura

```
src/
  drivers/            # sin cambios; se compilan los que solo usan HID
  metrics/
    ai_usage.cpp             # parser compartido
    antigravity_usage_model.cpp
    metrics_format.cpp
  i18n.h              # API compartida; carga propia en src/macos/i18n_macos.mm
  history_model.h     # modelo y persistencia TSV
  device_aliases.h
  alert_rules.h
  usage_alerts.h
  brands.cpp
  labels.cpp
  json_output.h
  macos/
    main_macos.mm           # NSApplication, status item, menú, polling
    settings_macos.mm       # NSUserDefaults, Application Support, login item
    i18n_macos.mm           # carga lang/*.txt del bundle y del usuario
    http_macos.mm           # NSURLSession síncrono con timeout
    opencode_token_macos.mm # Keychain
    opencode_usage_macos.cpp
    antigravity_usage_macos.mm
    hid_macos.cpp           # IOKit HID: EnumHid y HidDev
    report_descriptor.h     # parser de report descriptor, testeable
    devices_macos.cpp       # PollAllDevices con los drivers portables
    bluetooth_macos.mm      # system_profiler y perfil
    rfcomm_macos.mm         # IOBluetooth RFCOMM
    galaxy_buds_macos.mm
    nothing_ear_macos.mm
    history_macos.cpp       # persistencia del historial
    history_window.mm
    metrics_sampler_macos.cpp
    metrics_math.h          # cálculos puros, testeables
    sensors_macos.mm        # temperatura IOHID (best-effort)
    gpu_macos.mm            # IOReport (best-effort)
    update_macos.mm
macos/
  Makefile.macos
  Info.plist
build-macos.sh
```

## Matriz de paridad

| Función | Windows | macOS | Fase | Estado esperado |
|---|---|---|---|---|
| Uso OpenCode Go | WinHTTP + DPAPI | NSURLSession + Keychain | 1 | Completo |
| Uso Antigravity Gemini/Claude | WinHTTP + Credential Manager | NSURLSession + Keychain | 1 | Completo |
| Baterías HID (≈90 drivers) | HID Win32 | IOKit HID + mismos drivers | 2 | Completo, con ajustes por dispositivo |
| Ocultar/renombrar dispositivos | Registro | NSUserDefaults | 2 | Completo |
| Historial (registro) | Archivo local | TSV en Application Support | 2 | Completo |
| Historial (ventana) | Win32 GDI | NSWindow + NSBezierPath | 3 | Completo |
| AirPods / Magic / BT genérico | APIs Bluetooth Win32 | `system_profiler` | 3 | Completo si macOS reporta nivel |
| Galaxy Buds | Winsock RFCOMM | IOBluetooth RFCOMM | 3 | Completo |
| Nothing / CMF | Winsock RFCOMM | IOBluetooth RFCOMM | 3 | Completo |
| Fast Pair (niveles separados) | Anuncios BLE WinRT | — | — | No soportado |
| Phone Link | APIs Windows | — | — | No soportado |
| XInput | WinRT | — | — | No soportado |
| HeadsetControl | EXE incluido | — | — | No soportado |
| ATK serial | COM | — | — | No soportado |
| CPU % | GetSystemTimes | Mach `host_processor_info` | 4 | Completo |
| RAM % | GlobalMemoryStatusEx | Mach `host_statistics64` | 4 | Completo |
| Disco | GetDiskFreeSpaceEx | `statfs` | 4 | Completo |
| Temp CPU/SoC | PDH / helper | IOHID sensors | 4 | Best-effort |
| GPU % | PDH | IOReport | 4 | Best-effort |
| GPU temp / VRAM / SSD temp | PDH / IOCTL | — | — | Oculto |
| Alertas | Tray balloons | UNUserNotificationCenter | 1/4 | Completo |
| Inicio al arrancar | HKCU Run | SMAppService | 1 | Completo en /Applications |
| Actualización | Inno firmado | Aviso + release page | 5 | Parcial por diseño |

## Fases

1. **Fundación + IA**: build, bundle, barra de menú, i18n, Keychain, HTTP, OpenCode y Antigravity, ajustes, inicio al arrancar, alertas de uso, CI.
2. **Baterías HID**: parser de report descriptor, backend IOKit, todos los drivers portables, menú de dispositivos, historial en disco.
3. **Bluetooth e historial**: perfil del sistema, Galaxy Buds, Nothing/CMF, ventana de historial.
4. **Métricas del sistema**: CPU, RAM, disco, temperatura y GPU best-effort, ubicaciones y alertas.
5. **Distribución**: versión en el bundle, firma ad-hoc, zip, workflow de release y aviso de actualización.

## Verificación

- `./build-macos.sh test` compila y corre los tests portables y los tests puros nuevos.
- `Monitor --list`, `--json`, `--dump`, `--ai` y `--metrics` son la verificación de CLI en hardware real.
- CI `macos-14` compila y corre tests; el hardware real (MacBook Air M5) valida HID, Bluetooth y sensores.
- El build de Windows debe seguir pasando `make test` sin cambios.

## Riesgos

- IOKit HID no replica exactamente las convenciones de report ID de Windows; `hid_macos.cpp` necesita el parser de descriptor y ajustes por dispositivo.
- La temperatura por IOHID y la GPU por IOReport usan APIs no documentadas; si macOS las cambia, la métrica queda oculta, nunca rompe la app.
- `SMAppService` requiere que la app esté en `/Applications`; si no, el menú explica cómo moverla.
- Sin firma Developer ID, Gatekeeper pide confirmación la primera vez. Se documenta.
- `system_profiler` tarda segundos; siempre corre en background y con caché.
