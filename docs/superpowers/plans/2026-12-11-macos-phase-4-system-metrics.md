# Fase 4 — Métricas del sistema en macOS — Plan de implementación

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Mostrar CPU %, RAM %, espacio libre, temperatura del SoC y uso de GPU en la barra/menú, con ubicación configurable y alertas.

**Architecture:** `metrics::TakeSnapshot` se implementa en `src/macos/metrics_sampler_macos.cpp` con APIs Mach y `statfs`. La temperatura y la GPU son best-effort sobre IOHID/IOReport y se ocultan si fallan. La app compone el título con los ítems visibles y el menú ofrece ubicación, ventana y frecuencia.

**Tech Stack:** C++17, Mach (`host_processor_info`, `host_statistics64`), `statfs`, IOKit, IOReport, AppKit.

**Spec:** `docs/superpowers/specs/2026-12-11-macos-port-design.md`

## Global Constraints

- macOS 13+, arm64, sin admin ni helpers elevados.
- `TakeSnapshot` solo se llama desde un hilo de fondo; nunca desde el main thread.
- Una métrica sin fuente fiable queda `ok = false` y se oculta; nunca se muestra un valor inventado.
- No se usa `powermetrics` (requiere root).
- Las APIs privadas (IOHIDEventSystemClient, IOReport) se cargan con `dlsym` y se degradan sin crash.
- El build de Windows sigue pasando `make test`.

## Review Focus

1. La primera muestra de CPU no reporta 0 % ni 100 %: se necesita un delta válido. Test en Task 1.
2. RAM usa la fórmula de actividad (active + wired + compressed) y no divide por cero. Test en Task 1.
3. El disco usa el espacio libre real de APFS y no el tamaño total del contenedor. Test en Task 1.
4. Si IOHID/IOReport no están disponibles, la métrica queda oculta y `--metrics` imprime `--`, sin crash ni bucle de reintentos.
5. La composición del título y las alertas corren en el main thread; el sampler sigue en background.

---

### Task 1: Cálculos puros y tests

**Files:**
- Create: `src/macos/metrics_math.h`
- Create: `tests/macos_metrics_math_test.cpp`
- Modify: `macos/Makefile.macos` (test)

**Interfaces:**
- Produce:

```cpp
namespace macmetrics {
double CpuBusyPercent(unsigned long long idlePrev, unsigned long long totalPrev,
                      unsigned long long idleNow, unsigned long long totalNow);
double RamUsedPercent(unsigned long long activePages, unsigned long long wiredPages,
                      unsigned long long compressedPages, unsigned long long totalBytes,
                      unsigned long long pageSize);
double DiskFreePercent(unsigned long long freeBytes, unsigned long long totalBytes);
}
```

- [ ] **Step 1: Escribir el test**

```cpp
assert(macmetrics::CpuBusyPercent(100, 400, 150, 500) == 50.0);  // 1 - 50/100
assert(macmetrics::CpuBusyPercent(0, 0, 10, 20) == 0.0);         // sin delta
assert(macmetrics::CpuBusyPercent(200, 400, 100, 300) == 0.0);   // contador reiniciado
assert(macmetrics::RamUsedPercent(100, 50, 50, 1000, 10) == 20.0);
assert(macmetrics::RamUsedPercent(0, 0, 0, 0, 4096) == 0.0);
assert(macmetrics::DiskFreePercent(250, 1000) == 25.0);
assert(macmetrics::DiskFreePercent(0, 0) == 0.0);
```

- [ ] **Step 2: Ver que falla**

Run: `./build-macos.sh test`
Expected: falla porque `metrics_math.h` no existe.

- [ ] **Step 3: Implementar**

`CpuBusyPercent`: si `totalNow <= totalPrev` o `idleNow < idlePrev`, devolver 0; si no, `100 * (1 - (idleNow-idlePrev)/(totalNow-totalPrev))`, recortado a 0..100. `RamUsedPercent`: `100 * (active+wired+compressed) * pageSize / totalBytes`, recortado, 0 si `totalBytes == 0`. `DiskFreePercent`: `100 * free / total`, recortado, 0 si `total == 0`.

- [ ] **Step 4: Verificar**

Run: `./build-macos.sh test`
Expected: `ok`.

- [ ] **Step 5: Commit**

```bash
git add src/macos/metrics_math.h tests/macos_metrics_math_test.cpp macos/Makefile.macos
git commit -m "feat(macos): add pure system metric math"
```

---

### Task 2: Sampler Mach

**Files:**
- Modify: `src/metrics/metrics.h` (declaración Windows-only de `MetricsWorker`)
- Create: `src/macos/metrics_sampler_macos.cpp`
- Modify: `src/macos/main_macos.mm` (CLI `--metrics`)

**Interfaces:**
- Produce: `bool metrics::TakeSnapshot(metrics::Snapshot& out);`
- Consume: `macmetrics`, `statfs`.

- [ ] **Step 1: Confirmar el guard de `MetricsWorker`**

`src/metrics/metrics.h` ya debe tener `unsigned long __stdcall MetricsWorker(void* unused);` dentro de `#ifdef _WIN32` desde la fase 1. Si no, envolverlo ahora; macOS no usa ese worker.

- [ ] **Step 2: Implementar CPU**

`host_processor_info(mach_host_self(), PROCESSOR_CPU_LOAD_INFO, &count, &info, &infoCount)`; sumar por CPU los ticks `CPU_STATE_USER + CPU_STATE_SYSTEM + CPU_STATE_NICE + CPU_STATE_IDLE`; `vm_deallocate` del buffer. Guardar previos en estáticas; llenar `out.val[Id::CpuUsage]` y `ok` solo si hay delta.

- [ ] **Step 3: Implementar RAM y disco**

RAM: `host_statistics64(mach_host_self(), HOST_VM_INFO64, ...)`; `sysctlbyname("hw.memsize", ...)`; `host_page_size`; `macmetrics::RamUsedPercent`. Disco: `statfs("/", &st)`; `free = st.f_bavail * st.f_bsize`, `total = st.f_blocks * st.f_bsize`; llenar `out.diskFreeGb = free / 1e9`, `out.diskTotalGb`, `out.val[Id::DiskSpace] = DiskFreePercent`.

- [ ] **Step 4: Temperatura y GPU**

Llamar a `ReadSocTemperature` y `ReadGpuUsagePercent` (Tasks 3 y 4). Si devuelven `true`, llenar `CpuTemp` y `GpuUsage`; si no, dejar `ok = false`. `Vram`, `GpuTemp` y `SsdTemp` siempre `ok = false`. No tocar los campos `ai`/`ag`/`agClaude`: la app los copia antes de formatear.

- [ ] **Step 5: CLI**

`--metrics` llama `TakeSnapshot` e imprime `CPU <x>% RAM <y>% DISK <z>% TEMP <t>°C GPU <g>%`, con `--` para `ok=false`. Sirve para comparar con Monitor de Actividad y con `pmset`.

- [ ] **Step 6: Verificar**

Run: `./build/macos/Monitor.app/Contents/MacOS/Monitor --metrics`
Expected: CPU/RAM/disco con valores creíbles; temp/GPU con número o `--`.

Run: `./build-macos.sh test`
Expected: los tests existentes de `metrics_format` siguen pasando.

- [ ] **Step 7: Commit**

```bash
git add src/metrics/metrics.h src/macos/metrics_sampler_macos.cpp src/macos/main_macos.mm
git commit -m "feat(macos): sample CPU, RAM and disk with Mach APIs"
```

---

### Task 3: Temperatura del SoC (best-effort)

**Files:**
- Create: `src/macos/sensors_macos.mm`
- Modify: `src/macos/metrics_sampler_macos.cpp`
- Modify: `src/macos/main_macos.mm` (CLI `--sensors`)

**Interfaces:**
- Produce: `bool ReadSocTemperature(double& celsius);`
- Produce: `std::vector<std::string> ListTemperatureSensors();`

- [ ] **Step 1: Implementar la lectura**

Declarar `extern "C"` las funciones de `IOHIDEventSystemClient` y resolverlas con `dlsym(RTLD_DEFAULT, ...)`; si falta alguna, devolver `false`. Crear el cliente con `IOHIDEventSystemClientCreateWithType(kCFAllocatorDefault, kIOHIDEventSystemClientTypeSimple, nullptr)`, copiar servicios y, para cada uno:
- `IOHIDServiceClientCopyProperty(service, CFSTR("PrimaryUsagePage"))` = `0xff00`;
- `... "PrimaryUsage"` = `5`;
- `... "Product"` contiene `tdie` (case-insensitive);
- `IOHIDServiceClientCopyEvent(service, 15 /* temperature */, 0, 0)`;
- `IOHIDEventGetFloatValue(event, 15 << 16)`.

Devolver el máximo. `ListTemperatureSensors` devuelve `"<product>=<temp>"` para `--sensors`, sin filtro, para diagnosticar.

- [ ] **Step 2: Integrar**

En `TakeSnapshot`, si `ReadSocTemperature(t)` y `t > 0 && t < 150`, llenar `CpuTemp`. Si no, `ok = false`.

- [ ] **Step 3: Verificar**

Run: `./build/macos/Monitor.app/Contents/MacOS/Monitor --sensors`
Expected: lista sensores con nombres `PMU tdie...` y valores; si no hay, lista vacía.

Run: `--metrics`
Expected: `TEMP` con un valor cercano a lo que muestra una app de sensores, o `--`.

- [ ] **Step 4: Commit**

```bash
git add src/macos/sensors_macos.mm src/macos/metrics_sampler_macos.cpp src/macos/main_macos.mm
git commit -m "feat(macos): read SoC temperature from IOHID sensors"
```

---

### Task 4: Uso de GPU (experimental)

**Files:**
- Create: `src/macos/gpu_macos.mm`
- Modify: `src/macos/metrics_sampler_macos.cpp`

**Interfaces:**
- Produce: `bool ReadGpuUsagePercent(double& percent);`

- [ ] **Step 1: Implementar con IOReport**

Cargar `/System/Library/PrivateFrameworks/IOReport.framework/IOReport` con `dlopen`. Resolver `IOReportCopyChannelsInGroup`, `IOReportCreateSubscription`, `IOReportCreateSamples`, `IOReportCreateSamplesDelta`, `IOReportChannelGetChannelName`, `IOReportSimpleGetIntegerValue`. Si falta cualquiera, devolver `false`.

Suscribirse al grupo `GPU Stats`; tomar una muestra, esperar 200 ms, tomar otra, calcular el delta de los canales cuyo nombre contenga `Device Utilization`; devolver el valor recortado a 0..100. Liberar todos los CF con `CFRelease`.

- [ ] **Step 2: Integrar y degradar**

Si devuelve `true`, llenar `GpuUsage`; si no, `ok = false`. No reintentar más de una vez por muestra; un fallo no debe ralentizar el sampler.

- [ ] **Step 3: Verificar**

Run: `--metrics` con una carga de GPU (por ejemplo, un video 4K) y sin ella.
Expected: el valor sube y baja; si IOReport no está disponible, `--`.

- [ ] **Step 4: Commit**

```bash
git add src/macos/gpu_macos.mm src/macos/metrics_sampler_macos.cpp
git commit -m "feat(macos): read GPU utilization via IOReport (best effort)"
```

---

### Task 5: Barra, menú, ubicaciones y alertas

**Files:**
- Modify: `src/macos/main_macos.mm`

**Interfaces:**
- Ajustes: `MetricWhere.<id>` (int: 0 barra, 1 menú, 2 oculto), `MetricDisplay.Disk` (0 GB libres, 1 % libre, 2 % usado), `MetricInterval` (1/2/5 s), `TempAlerts`/`UsageAlerts` (bool), `TempAlertThreshold` (80), `UsageAlertThreshold` (90).
- Consume: `metrics::Snapshot`, `metrics::FormatPercent/FormatTemp/FormatGb`, `metrics::SelectOverflowPhase`, `metrics::ShouldNotifyTemp`, `metrics::UsageShouldNotify`.

- [ ] **Step 1: Defaults**

Barra: `CpuUsage`, `RamUsage`, `DiskSpace`, `OpenCodeUsage`, `AntigravityUsage`, `AntigravityClaudeUsage`. Menú: `CpuTemp`, `GpuUsage`. Ocultos: `Vram`, `GpuTemp`, `SsdTemp`. `GpuUsage` también se oculta si `ok=false`.

- [ ] **Step 2: Componer el título**

Por cada métrica en barra, un `OverflowItem` con `wFull` = ancho de `<glyph> <valor>` medido con `NSFont`, `wGlyph` = solo glifo, `wValue` = solo valor. Llamar `SelectOverflowPhase(items, 520, 8, 6, 4)` y respetar `hidden`/`keepIndex`. Glyphs: CPU `◔`, RAM `▤`, disco `▣`, AI `◎`. Incluir los dispositivos al final, con prioridad menor que una batería baja.

- [ ] **Step 3: Menú `Métricas`**

Por métrica soportada: submenú con ubicación (Barra/Menú/Oculto) y, para disco, modo de visualización; para IA, ventana. Frecuencia global 1/2/5 s. `Alertas`: toggles de temperatura y uso con umbrales 80/90; un cambio reprograma el timer del sampler.

- [ ] **Step 4: Notificaciones**

Temperatura: `ShouldNotifyTemp(sev, latched)` con `severity = metrics::SeverityFor(id, temp)`; uso: `UsageShouldNotify(value, threshold, latched)`. Enviar por `UNUserNotificationCenter`; resetear el latch con `ResetLatch`/`UsageResetLatch`.

- [ ] **Step 5: Verificar**

Run: `./build-macos.sh`
Expected: compila.

En el Mac: cambiar CPU a `Menú` la quita de la barra; subir la frecuencia a 1 s actualiza más rápido; una temperatura sobre el umbral dispara una notificación una sola vez.

- [ ] **Step 6: Commit**

```bash
git add src/macos/main_macos.mm
git commit -m "feat(macos): metric locations, display modes and alerts"
```

---

## Self-review

- Cobertura: matemática (Task 1), CPU/RAM/disco (Task 2), temperatura (Task 3), GPU (Task 4), UI/alertas (Task 5).
- Las métricas no disponibles quedan ocultas; no hay valores falsos.
- `powermetrics` y cualquier elevación quedan fuera.
- La fase 5 solo empaqueta y distribuye; no cambia la lógica de métricas.
