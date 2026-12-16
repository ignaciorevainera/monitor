# Fase 3 — Bluetooth, earbuds e historial (macOS) — Plan de implementación

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Añadir baterías Bluetooth que macOS conoce (AirPods, Magic devices, auriculares), Galaxy Buds y Nothing/CMF por RFCOMM, y la ventana de historial de 30 días.

**Architecture:** `system_profiler SPBluetoothDataType -json` corre en background con caché de 5 minutos y se parsea con Foundation. Galaxy Buds y Nothing usan `IOBluetooth` RFCOMM con los protocolos portables ya existentes. La ventana de historial es AppKit sobre `battery_history::Store`.

**Tech Stack:** C++17, Objective-C++/ARC, Foundation, AppKit, IOBluetooth, clang.

**Spec:** `docs/superpowers/specs/2026-12-11-macos-port-design.md`

## Global Constraints

- macOS 13+, arm64, sin dependencias nuevas.
- `system_profiler` y RFCOMM solo en hilos de fondo; timeouts duros (20 s y 4 s).
- Nada de CoreBluetooth ni de anuncios BLE: no se puede correlacionar la dirección pública.
- Los drivers RFCOMM son read-only; la única escritura permitida es la consulta documentada de Nothing (`BuildBatteryQuery`).
- Cerrar el canal RFCOMM en todos los caminos, incluidos timeout y error.
- El historial usa el modelo portable; no se duplica serialización.
- El build de Windows sigue pasando `make test`.

## Review Focus

1. El parser de `system_profiler` acepta `device_batteryLevelMain/Left/Right/Case` y las claves viejas `device_battery_level_main`, con y sin `%`. Test con fixture en Task 1.
2. Solo se muestran dispositivos conectados; un nivel ausente no se convierte en 0 %.
3. Un dispositivo ya reportado por un driver HID no se duplica por nombre en el fallback Bluetooth.
4. RFCOMM cierra el canal y libera el delegado en timeout, error y éxito; un earbud colgado no bloquea el poll más de 4 s.
5. La ventana de historial no modifica el store ni bloquea el main thread al leer el archivo.

---

### Task 1: Parser del perfil Bluetooth

**Files:**
- Create: `src/macos/bluetooth_profile.h`
- Create: `src/macos/bluetooth_profile.mm`
- Create: `tests/macos_bluetooth_profile_test.cpp`
- Modify: `macos/Makefile.macos` (test, `-framework Foundation`)

**Interfaces:**
- Produce:

```cpp
struct BluetoothProfileDevice {
    std::string name;
    std::string address;
    int mainLevel = -1, left = -1, right = -1, caseLevel = -1;
    DeviceKind kind = DeviceKind::Other;
};
std::vector<BluetoothProfileDevice> ParseBluetoothProfileJson(const std::string& json);
```

- [ ] **Step 1: Escribir el test**

Fixture mínimo:

```cpp
const char* json = R"({
  "SPBluetoothDataType": [{
    "device_connected": [
      { "AirPods Pro": {
          "device_address": "B4-40-A4-B2-79-EE",
          "device_minorType": "Headphones",
          "device_batteryLevelLeft": "80%",
          "device_batteryLevelRight": "75%",
          "device_batteryLevelCase": "40%"
      }},
      { "Magic Mouse": {
          "device_address": "AA-BB-CC-DD-EE-FF",
          "device_minorType": "Mouse",
          "device_batteryLevelMain": "83%"
      }},
      { "No Battery Device": {
          "device_address": "11-22-33-44-55-66",
          "device_minorType": "Keyboard"
      }}
    ]
  }]
})";
auto d = ParseBluetoothProfileJson(json);
assert(d.size() == 2);
assert(d[0].name == "AirPods Pro" && d[0].left == 80 && d[0].right == 75 && d[0].caseLevel == 40);
assert(d[0].mainLevel == -1 && d[0].kind == DeviceKind::Headset);
assert(d[1].name == "Magic Mouse" && d[1].mainLevel == 83 && d[1].kind == DeviceKind::Mouse);
```

- [ ] **Step 2: Ver que falla**

Run: `./build-macos.sh test`
Expected: falla porque no existe el parser.

- [ ] **Step 3: Implementar**

`ParseBluetoothProfileJson` convierte el string a `NSData` y usa `NSJSONSerialization`. Recorre `SPBluetoothDataType[0].device_connected`; cada elemento es un diccionario de una sola clave (nombre) → diccionario de datos. Lee las claves camelCase y, si faltan, `device_battery_level_main`. Parsea enteros quitando `%`; descarta valores fuera de 0..100. `kind` por `device_minorType`/`device_majorType`: contiene `Headphone`/`Headset`/`Speaker` → `Headset`; `Mouse`/`Trackpad` → `Mouse`; `Keyboard` → `Keyboard`; `Game`/`Controller` → `Gamepad`; resto `Other`. Si no hay ningún nivel, no se emite.

- [ ] **Step 4: Verificar**

Run: `./build-macos.sh test`
Expected: `ok`.

- [ ] **Step 5: Commit**

```bash
git add src/macos/bluetooth_profile.h src/macos/bluetooth_profile.mm tests/macos_bluetooth_profile_test.cpp macos/Makefile.macos
git commit -m "feat(macos): parse system Bluetooth profile"
```

---

### Task 2: Fallback Bluetooth en `PollAllDevices`

**Files:**
- Create: `src/macos/bluetooth_macos.mm`
- Modify: `src/macos/devices_macos.cpp`

**Interfaces:**
- Produce: `void PollBluetoothMac(PollContext& ctx);`
- Consume: `ParseBluetoothProfileJson`, `IsDuplicateBluetoothDevice`.

- [ ] **Step 1: Implementar el runner**

`PollBluetoothMac` usa `NSTask` con `/usr/sbin/system_profiler` y argumentos `SPBluetoothDataType -json`. `NSPipe` de salida, timeout de 20 s, máximo 4 MiB. Si falla, no emite nada. Caché global de 5 minutos protegida por mutex; `Refresh now` la invalida (exponer `void ResetBluetoothCache();`).

- [ ] **Step 2: Convertir a `DeviceStatus`**

Para cada `BluetoothProfileDevice`:
- `key = L"bt:" + Wide(address)` (si no hay address, `bt:<name>`);
- `name`, `via = L"Bluetooth"`, `kind`;
- `percent = mainLevel >= 0 ? mainLevel : (left/right presentes ? min : -1)`;
- `detail = L"L <left>%, R <right>%, case <case>%"` solo con las partes presentes;
- `connected = true`, `graceSec = 300`;
- omitir si `IsDuplicateBluetoothDevice(s, ctx.out)` o si ya existe un `DeviceStatus` con el mismo nombre y `key` que no empiece por `bt:`.

Llamar `PollBluetoothMac(ctx)` al final de `PollAllDevices`, después de `PollMaono` y antes de devolver.

- [ ] **Step 3: Verificar**

Run: `./build-macos.sh && ./build/macos/Monitor.app/Contents/MacOS/Monitor --list`
Expected: con AirPods o un mouse Magic conectado, aparece una línea `Bluetooth` con el nivel; los dispositivos HID ya reportados no se duplican.

- [ ] **Step 4: Commit**

```bash
git add src/macos/bluetooth_macos.mm src/macos/devices_macos.cpp
git commit -m "feat(macos): report battery of connected Bluetooth devices"
```

---

### Task 3: Helper RFCOMM (IOBluetooth)

**Files:**
- Create: `src/macos/rfcomm_macos.h`
- Create: `src/macos/rfcomm_macos.mm`
- Modify: `macos/Makefile.macos` (`-framework IOBluetooth -Wno-deprecated-declarations` para este archivo)

**Interfaces:**
- Produce:

```cpp
bool RfcommExchange(const std::string& address,
                    const unsigned char serviceUuid[16],
                    const std::vector<unsigned char>& write,
                    int openTimeoutMs, int readTimeoutMs,
                    std::vector<unsigned char>& received);
```

- [ ] **Step 1: Implementar**

- `IOBluetoothDevice deviceWithAddressString:[NSString stringWithUTF8String:address.c_str()]`; si `!device.isConnected`, salir.
- `IOBluetoothSDPUUID uuidWithBytes:serviceUuid length:16`; `getServiceRecordForUUID:`; `getRFCOMMChannelID:&`.
- `openRFCOMMChannelSync:withChannelID:delegate:` con un delegado `NSObject` que acumula en `rfcommChannelData:data:length:` y señaliza en `rfcommChannelOpenComplete:status:`.
- Si hay `write`, `writeSync:length:` (máximo 16 bytes).
- Bombear `CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.02, true)` hasta `readTimeoutMs`; devolver `received` cuando el delegado tenga datos.
- `closeChannel` en una guarda RAII o en todos los returns.

- [ ] **Step 2: Verificar compilación**

Run: `./build-macos.sh`
Expected: compila sin errores; los avisos de deprecación de IOBluetooth están silenciados solo en este archivo.

- [ ] **Step 3: Commit**

```bash
git add src/macos/rfcomm_macos.h src/macos/rfcomm_macos.mm macos/Makefile.macos
git commit -m "feat(macos): add RFCOMM exchange helper"
```

---

### Task 4: Galaxy Buds

**Files:**
- Create: `src/macos/galaxy_buds_macos.mm`
- Modify: `src/macos/devices_macos.cpp`

**Interfaces:**
- Produce: `void PollGalaxyBudsMac(PollContext& ctx);`
- Consume: `RfcommExchange`, `GalaxyBuds::FindStatus`.

- [ ] **Step 1: Implementar**

Recorrer `[IOBluetoothDevice pairedDevices]`; filtrar `isConnected` y nombre que contenga `buds` (case-insensitive). Para cada uno, probar en orden:
1. `2E73A4AD-332D-41FC-90E2-16BEF06523F2` (Buds2 y posteriores), framing nuevo;
2. `00001101-0000-1000-8000-00805F9B34FB` (SPP estándar), framing nuevo;
3. `00001102-0000-1000-8000-00805F9B34FD` (original), framing legacy.

Usar `GalaxyBuds::FindStatus(received.data(), received.size(), legacy, st)`. Si hay estado:
`key = L"galaxybuds:" + Wide(address)`, `name`, `via = L"Bluetooth"`, `kind = Headset`, `percent = min(left,right)` (o el presente), `detail = L"L x%, R y%, case z%"`, `graceSec = 180`.

- [ ] **Step 2: Verificar**

Con Galaxy Buds conectados: `Monitor --list` muestra `Galaxy Buds... [Bluetooth] L ..% R ..% ...`. Sin buds, no bloquea más de ~4 s.

- [ ] **Step 3: Commit**

```bash
git add src/macos/galaxy_buds_macos.mm src/macos/devices_macos.cpp
git commit -m "feat(macos): read Galaxy Buds battery over RFCOMM"
```

---

### Task 5: Nothing / CMF

**Files:**
- Create: `src/macos/nothing_ear_macos.mm`
- Modify: `src/macos/devices_macos.cpp`

**Interfaces:**
- Produce: `void PollNothingEarMac(PollContext& ctx);`
- Consume: `RfcommExchange`, `NothingEar::BuildBatteryQuery`, `NothingEar::FindStatus`.

- [ ] **Step 1: Implementar**

Mismo patrón que Galaxy, con UUID `AEAC4A03-DFF5-498F-843A-34487CF133EB` y nombres que contengan `nothing`/`cmf`/`ear (`. Enviar `BuildBatteryQuery(1)` (10 bytes) y leer hasta 2 s. Estado:
`key = L"nothingear:" + Wide(address)`, `percent = min(left,right)`, `charging = leftCharging || rightCharging`, `detail` con L/R/case, `graceSec = 180`.

- [ ] **Step 2: Verificar**

Con Nothing Ear conectados: `Monitor --list` muestra el nivel; sin ellos, no hay error visible.

- [ ] **Step 3: Commit**

```bash
git add src/macos/nothing_ear_macos.mm src/macos/devices_macos.cpp
git commit -m "feat(macos): query Nothing and CMF earbuds over RFCOMM"
```

---

### Task 6: Ventana de historial

**Files:**
- Create: `src/macos/history_window.h`
- Create: `src/macos/history_window.mm`
- Modify: `src/macos/main_macos.mm` (item `Historial…` en el submenú de cada dispositivo)

**Interfaces:**
- Produce:

```cpp
namespace history_ui {
void Show(const std::wstring& key, const std::wstring& name);
void Reload();
void CloseAll();
}
```

- [ ] **Step 1: Implementar la ventana**

`NSWindow` de 640×420, sin redimensionar. Controles: título con el nombre, etiqueta de estadísticas (`min`, `max`, `último`, `cambio`, `muestras`) y una vista custom `HistoryChartView` que dibuja:
- fondo y grilla en 0/25/50/75/100 %;
- una línea `NSBezierPath` con las muestras de `history::Store().For(key, now - 30*24*3600, now)`;
- eje X relativo a la primera y última muestra.

Debajo, la estimación de autonomía: `battery_history::EstimateRuntime(samples, now)`; mostrar `Ready` como `~X h`, `Charging`, `Stale`, `Insufficient` o `Flat` con textos `T()`.

- [ ] **Step 2: Conectar**

Menú de dispositivo: `Historial…` llama `history_ui::Show(s.key, s.name)`. `Reload()` se llama al abrir y cuando llega un poll nuevo si la ventana está visible. `CloseAll()` en `applicationWillTerminate:`.

- [ ] **Step 3: Verificar**

Run: `./build-macos.sh`
Expected: compila.

Con historial de varios días: la ventana muestra la curva y las estadísticas; con pocos datos, muestra `Datos insuficientes` y no divide por cero.

- [ ] **Step 4: Commit**

```bash
git add src/macos/history_window.h src/macos/history_window.mm src/macos/main_macos.mm
git commit -m "feat(macos): show 30-day battery history window"
```

---

## Self-review

- Cobertura: perfil Bluetooth (Tasks 1-2), RFCOMM (Task 3), Galaxy (Task 4), Nothing (Task 5), historial (Task 6).
- Fast Pair, Phone Link, XInput y HeadsetControl quedan fuera por limitaciones del sistema, documentadas en el spec.
- Los parsers de protocolo se reutilizan; no se reescriben CRC ni framing.
- El historial se lee del store existente; no hay un segundo formato.
