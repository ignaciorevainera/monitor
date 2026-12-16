# Fase 2 — Baterías HID en macOS — Plan de implementación

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Leer las baterías de los dispositivos HID con los drivers portables existentes, mostrarlas en el menú y registrar el historial local.

**Architecture:** `src/macos/hid_macos.cpp` implementa la misma interfaz `HidColl`/`HidDev` que Win32 y Linux sobre IOKit. Un parser de report descriptor separa las colecciones de la misma forma que `hid_linux.cpp`. `devices_macos.cpp` llama a los drivers sin dependencias de Windows en el mismo orden que `src/devices.cpp`.

**Tech Stack:** C++17, IOKit (IOHIDDevice), AppKit, Foundation, clang.

**Spec:** `docs/superpowers/specs/2026-12-11-macos-port-design.md`

## Global Constraints

- macOS 13+, arm64, sin frameworks de terceros.
- No tocar `src/devices.cpp`, `src/hid.cpp`, `src/hid.h` en la rama Windows salvo el bloque `#elif defined(__APPLE__)` indicado.
- Los drivers siguen siendo read-only y con timeout; ningún driver debe bloquear más de ~4 s por colección.
- El poll de dispositivos nunca corre en el hilo principal.
- Las claves de dispositivo deben ser estables entre polls y reconexiones.
- El build de Windows sigue pasando `make test`.

## Review Focus

1. Un dispositivo compuesto expone una `HidColl` por colección de aplicación, con la página/uso y longitudes correctas. Test del parser en Task 1.
2. Los reportes con número no duplican el byte de report ID al leer ni al escribir. Verificación con un mouse Logitech y un teclado con feature reports.
3. Un `IOHIDDeviceOpen` que falla no frena el poll ni el menú; el dispositivo simplemente no aparece.
4. El poll y la actualización del menú no comparten estado sin lock; la UI se actualiza solo en el main thread.
5. Dos dispositivos con el mismo nombre no se pisan: claves `StableKey` y alias separados.

---

### Task 1: Compatibilidad y parser de report descriptor

**Files:**
- Modify: `src/platform_compat.h` (añadir `_wcsicmp` para no-Windows)
- Create: `src/macos/report_descriptor.h`
- Create: `tests/macos_report_descriptor_test.cpp`
- Modify: `macos/Makefile.macos` (test)

**Interfaces:**
- Produce:

```cpp
namespace mac_hid {
struct CollectionInfo {
    USHORT usagePage = 0, usage = 0;
    USHORT inputBytes = 0, outputBytes = 0, featureBytes = 0;
    bool numbered = false;
};
std::vector<CollectionInfo> ParseReportDescriptor(const unsigned char* data, size_t size);
}
```

- [ ] **Step 1: Escribir el test**

```cpp
#include "../src/macos/report_descriptor.h"
#include <cassert>
#include <cstdio>

int main() {
    const unsigned char mouse[] = {
        0x05,0x01, 0x09,0x02, 0xA1,0x01, 0x85,0x01,
        0x09,0x01, 0xA1,0x00, 0x05,0x09, 0x19,0x01,
        0x29,0x05, 0x15,0x00, 0x25,0x01, 0x95,0x05,
        0x75,0x01, 0x81,0x02, 0x95,0x01, 0x75,0x03,
        0x81,0x01, 0x05,0x01, 0x09,0x30, 0x09,0x31,
        0x15,0x81, 0x25,0x7F, 0x75,0x08, 0x95,0x02,
        0x81,0x06, 0xC0, 0xC0
    };
    auto c = mac_hid::ParseReportDescriptor(mouse, sizeof(mouse));
    assert(c.size() == 1);
    assert(c[0].usagePage == 0x01 && c[0].usage == 0x02);
    assert(c[0].inputBytes == 4 && c[0].outputBytes == 0 && c[0].featureBytes == 0);
    assert(c[0].numbered);

    const unsigned char feature[] = {
        0x06,0x00,0xFF, 0x09,0x01, 0xA1,0x01, 0x85,0x02,
        0x09,0x01, 0x15,0x00, 0x26,0xFF,0x00, 0x75,0x08,
        0x95,0x04, 0xB1,0x02, 0xC0
    };
    auto f = mac_hid::ParseReportDescriptor(feature, sizeof(feature));
    assert(f.size() == 1);
    assert(f[0].usagePage == 0xFF00 && f[0].usage == 0x01);
    assert(f[0].featureBytes == 5 && f[0].numbered);
    puts("ok");
}
```

- [ ] **Step 2: Ver que falla**

Run: `./build-macos.sh test`
Expected: falla porque `report_descriptor.h` no existe.

- [ ] **Step 3: Implementar**

Portar el parser de `src/linux/hid_linux.cpp` (función `ParseReportDescriptor` y `ItemData`), añadiendo `numbered` cuando aparece un `Report ID` distinto de 0. Calcular bytes como `(bits + 7) / 8 + (numbered ? 1 : 0)`, igual que Linux.

Añadir en `platform_compat.h` (rama no-Windows):

```cpp
#include <wchar.h>
inline int _wcsicmp(const wchar_t* a, const wchar_t* b) { return wcscasecmp(a, b); }
```

`atk_keyboard.cpp` lo necesita y no existe en libc++.

- [ ] **Step 4: Verificar**

Run: `./build-macos.sh test`
Expected: `ok`.

- [ ] **Step 5: Commit**

```bash
git add src/platform_compat.h src/macos/report_descriptor.h tests/macos_report_descriptor_test.cpp macos/Makefile.macos
git commit -m "feat(macos): parse HID report descriptors"
```

---

### Task 2: Backend IOKit (`EnumHid` y `HidDev`)

**Files:**
- Modify: `src/hid.h` (miembros privados de macOS)
- Create: `src/macos/hid_macos.cpp`

**Interfaces:**
- Consume: `mac_hid::ParseReportDescriptor`
- Produce: todas las funciones de `src/hid.h`: `EnumHid`, `HidDev::Open/OpenReadOnly/OpenFeatureOnly/Close/Write/Read/SetOutputAndRead/Flush/SetFeature/GetFeature/GetFeatureByte/GetInputReport`, `HidProduct`, `Hex4`, `Clamp100`, `MapTo100`, `Interpolate`, `GuessKind`, `KindFromCollections`.

- [ ] **Step 1: Extender `hid.h`**

Dentro del bloque no-Windows actual, separar macOS:

```cpp
#elif defined(__APPLE__)
    bool ok() const { return dev_ != nullptr; }
    void* dev_ = nullptr;      // IOHIDDeviceRef retenido
    void* readCtx_ = nullptr;  // ReadContext*
    bool numbered_ = false;
#else
    int fd_ = -1;  // /dev/hidrawN
    bool ok() const { return fd_ >= 0; }
#endif
```

- [ ] **Step 2: Implementar `EnumHid`**

Usar `IOServiceMatching(kIOHIDDeviceKey)` + `IOServiceGetMatchingServices(kIOMainPortDefault, ...)`. Para cada servicio:
- `IOHIDDeviceCreate(kCFAllocatorDefault, service)`;
- leer `kIOHIDVendorIDKey`, `kIOHIDProductIDKey`, `kIOHIDProductKey`, `kIOHIDReportDescriptorKey`;
- `IORegistryEntryGetRegistryEntryID` para el id estable;
- parsear el descriptor y crear una `HidColl` por `CollectionInfo`; `path = "<registryID>:<index>"`, `iface = -1`, `product` del property;
- guardar en un mapa global `path -> { IOHIDDeviceRef retenido, CollectionInfo }` protegido por mutex; reconstruirlo en cada `EnumHid`.

Si el descriptor no se puede leer, usar `kIOHIDMaxInputReportSizeKey`, `kIOHIDMaxOutputReportSizeKey` y `kIOHIDMaxFeatureReportSizeKey` con `numbered = true`.

- [ ] **Step 3: Implementar `HidDev`**

- `Open`: buscar el path en el mapa, `CFRetain` del device, `IOHIDDeviceOpen(dev, kIOHIDOptionsTypeNone)`, crear `ReadContext` (mutex, condition_variable, buffer de `inLen`, flag ready), `IOHIDDeviceRegisterInputReportCallback`, `IOHIDDeviceScheduleWithRunLoop(dev, CFRunLoopGetCurrent(), kCFRunLoopDefaultMode)`.
- `OpenReadOnly` y `OpenFeatureOnly`: mismo camino (IOKit no distingue).
- `Read`: bombear `CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, true)` hasta el deadline; el callback copia el reporte; si `numbered_`, anteponer el report ID; después descartar un primer byte 0 (convención hidapi). Devolver el tamaño o -1.
- `Write`: si `numbered_`, `reportId = data[0]` y payload `data+1`; si no, `reportId = 0` y payload completo. Llamar `IOHIDDeviceSetReport(dev, kIOHIDReportTypeOutput, reportId, payload, len)`.
- `SetFeature`/`GetFeature`/`GetFeatureByte`/`GetInputReport`: misma conversión con `kIOHIDReportTypeFeature`/`Input`.
- `SetOutputAndRead`: set output y luego `Read`.
- `Flush`: descartar el buffer pendiente del contexto.
- `Close`: unschedule, unregister callback, `IOHIDDeviceClose`, `CFRelease`, borrar `ReadContext`.

- [ ] **Step 4: Verificar con hardware**

Run: `./build/macos/Monitor.app/Contents/MacOS/Monitor --dump`
Expected: lista los HID conectados con `VID:PID`, uso y longitudes; un mouse inalámbrico muestra una colección de uso `0001:0002` y longitudes coherentes.

- [ ] **Step 5: Commit**

```bash
git add src/hid.h src/macos/hid_macos.cpp
git commit -m "feat(macos): IOKit HID backend"
```

---

### Task 3: Orquestación de drivers y CLI

**Files:**
- Create: `src/macos/devices_macos.cpp`
- Modify: `src/macos/main_macos.mm` (CLI `--list`, `--dump`, `--json`)
- Modify: `macos/Makefile.macos` (fuentes de drivers)

**Interfaces:**
- Produce: `std::vector<DeviceStatus> PollAllDevices();`
- Produce: `std::wstring DumpHidCollections();`
- Consume: `macsettings::LoadString`, `json_output.h`.

- [ ] **Step 1: Escribir `devices_macos.cpp`**

Copiar el orden de `src/devices.cpp` omitiendo los drivers Windows-only y las llamadas equivalentes:

```cpp
PollGlorious, PollAula, PollAulaMouse, PollEweadn, PollDareu, PollZenith,
PollDarmoshark, PollDarmosharkNrf, PollAtkKeyboard, PollRedragonEvision,
PollPulsar, PollAtkBitmouse, PollChimera, PollKysona, PollKeychron,
PollCherry, PollNuphy, PollArbiter, PollLamzu, PollEndgame, PollEndgameWe,
PollVaxee, PollWlmouse, PollFinalmouse, PollScyrox, PollNinjutso, PollSprime,
PollRawm, PollAkko, PollRongyuan, PollSonix, PollViaDongle, PollSemico,
PollAjazzAk992, PollSonyInzone, PollFractal, PollJabra, PollJbl, PollRog,
PollZowie, PollRoyalKludge, PollMchose, PollMchoseA5, PollRapoo, PollAreson,
PollMchoseG3, PollMsi, PollMachenike, PollNiceboy, PollMchoseModern,
PollMchoseHeadset, PollVgn, PollMchoseKeyboard, PollMiscMice, PollFantech,
PollRazerHeadsets, PollBarracudaPro, PollHyperX, PollLogitechG435, PollAstro,
PollLogitech, PollRazer, PollSteelSeriesElite, PollSteelSeries, PollAudeze,
PollEndorfy, PollTurtleBeach, PollAkg, PollNzxt, PollPlantronics, PollCorsair,
PollCoolerMaster, PollPlayStation, PollSwitchPro, PollSteamController,
PollGameSir, PollFlydigi, PollGameSirCyclone, Poll8BitDo, PollBeitong,
PollMoondrop, PollDarkrim, PollAlienware, PollMaono
```

No llamar: `PollAtkSerial`, `PollAirPods`, `PollPhoneLink`, `PollGalaxyBuds`, `PollNothingEar`, `PollGameSirBle`, `PollHeadsetControl`, `PollBluetooth`, `PollGenericHid`, `PollXInput`. Se incorporan en la fase 3 o quedan fuera.

`IgnoredDevices()`: leer `IgnoreDevices` de `macsettings` (formato `"28BD:0947, 046D:C547"`) y filtrar las colecciones antes de los drivers.

`DumpHidCollections()`: mismo formato que Linux (`VID:PID IF UsagePg:Usage In Out Feat Product`) + `DumpXentaFrames()` + `DumpAstroFrames()`.

- [ ] **Step 2: Lista de fuentes del Makefile**

Compilar todos los `.cpp` de `src/drivers/` excepto: `airpods.cpp`, `atk_serial.cpp`, `ble_adverts.cpp`, `galaxy_buds.cpp`, `gamesir_ble.cpp`, `generic.cpp`, `nothing_ear.cpp`, `phonelink.cpp`, `headsetcontrol.cpp`, `xinput.cpp`. Añadir `src/macos/hid_macos.cpp`, `src/macos/devices_macos.cpp`.

- [ ] **Step 3: CLI**

`--list` imprime `name [via] status (key)` como Linux. `--json` usa `DevicesToJson(PollAllDevices())`. `--dump` usa `DumpHidCollections()`. Todos en inglés.

- [ ] **Step 4: Verificar**

Run: `./build-macos.sh && ./build/macos/Monitor.app/Contents/MacOS/Monitor --list`
Expected: aparecen el mouse/teclado conectados con porcentaje, o `No devices with battery info found.`.

Run: `./build/macos/Monitor.app/Contents/MacOS/Monitor --json | python3 -m json.tool`
Expected: JSON válido.

- [ ] **Step 5: Commit**

```bash
git add src/macos/devices_macos.cpp src/macos/main_macos.mm macos/Makefile.macos
git commit -m "feat(macos): poll HID batteries with the portable drivers"
```

---

### Task 4: Menú de dispositivos, ocultar y renombrar

**Files:**
- Modify: `src/macos/main_macos.mm`

**Interfaces:**
- Ajustes: `HiddenDevices` (array de strings), `DeviceAliases` (diccionario string→string), `HideLastKnownDevices` (bool), `ShowDisconnectedDevices` (bool).
- Consume: `aliases::ValidName`, `aliases::DisplayName`, `alerts::ShouldNotify`.

- [ ] **Step 1: Poll en background**

Un `dispatch_queue_t` serial propio. Cada 60 s (y con `Refresh now`): `dispatch_async(queue, ^{ auto list = PollAllDevices(); dispatch_async(main, ^{ [self applyDevices:list]; }); });`. `applyDevices` corre solo en main y guarda `std::vector<DeviceStatus> devices_`.

- [ ] **Step 2: Sección `Dispositivos` del menú**

Ordenar con el mismo `KindOrder` de Linux (headset, mouse, keyboard, gamepad, phone, other). Por dispositivo, un `NSMenuItem` con submenú:
- título: `<nombre>: <StatusText>`;
- `Ocultar`/`Mostrar` (toggle en `HiddenDevices`);
- `Renombrar…` (NSAlert + NSTextField; valida con `aliases::ValidName`, máx. 64);
- `Restablecer nombre`.

`HideLastKnownDevices` y `ShowDisconnectedDevices` como toggles al final de la sección.

- [ ] **Step 3: Alertas de batería**

Por dispositivo, si `alerts::ShouldNotify(s, threshold, warned[key])`, enviar notificación `<nombre> está al <percent>%`. Umbral por defecto 15; overrides en `BatteryAlertOverrides` (diccionario string→int) con los valores de `alerts::kThresholds` o `alerts::kDisabled`.

- [ ] **Step 4: Verificar**

Run: `./build-macos.sh`
Expected: compila.

En el Mac: el menú lista los dispositivos; ocultar uno lo quita de la barra/menú; renombrar persiste tras reiniciar.

- [ ] **Step 5: Commit**

```bash
git add src/macos/main_macos.mm
git commit -m "feat(macos): device menu, hiding, aliases and low-battery alerts"
```

---

### Task 5: Historial en disco

**Files:**
- Create: `src/macos/history_macos.h`
- Create: `src/macos/history_macos.cpp`
- Modify: `src/macos/main_macos.mm`

**Interfaces:**
- Consume: `battery_history::Store`, `battery_history::Sample` (de `history_model.h`).
- Produce:

```cpp
namespace history {
void Initialize(bool demo);
void Observe(const std::vector<DeviceStatus>& devices, long long nowUnix);
battery_history::Store& Store();
std::string FilePath();
}
```

- [ ] **Step 1: Implementar**

`FilePath()` = `macsettings::DataDir() + "/history.tsv"`. `Initialize` carga el archivo si existe, llama `Prune(now)` y crea el directorio. `Observe` agrega una muestra por dispositivo conectado, despierto y con `percent >= 0`; `Store::Record` ya aplica los intervalos de 60 s/30 min. Guardar de forma atómica: escribir `history.tsv.tmp` y `std::filesystem::rename`. Máximo 16 000 muestras (lo impone el modelo).

- [ ] **Step 2: Conectar**

`applicationDidFinishLaunching:` llama `history::Initialize(false)`; cada `applyDevices` llama `history::Observe(devices_, time(nullptr))`.

- [ ] **Step 3: Verificar**

Run: `./build-macos.sh` y usar la app unos minutos.
Expected: `~/Library/Application Support/Monitor/history.tsv` existe y cada línea tiene `timestamp<TAB>hexkey<TAB>percent<TAB>charging`.

- [ ] **Step 4: Commit**

```bash
git add src/macos/history_macos.h src/macos/history_macos.cpp src/macos/main_macos.mm
git commit -m "feat(macos): record battery history locally"
```

---

## Self-review

- Cobertura: parser (Task 1), backend (Task 2), drivers (Task 3), menú/alias/alertas (Task 4), historial (Task 5).
- `hid.h` solo cambia en el bloque macOS; Windows conserva `HANDLE` y Linux `fd_`.
- Los drivers que dependen de WinUSB/SetupAPI/COM quedan explícitamente fuera y se retoman en la fase 3 o nunca.
- La ventana de historial no está en esta fase; el dato ya se graba para la fase 3.
