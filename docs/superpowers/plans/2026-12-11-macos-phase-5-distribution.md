# Fase 5 — Distribución macOS — Plan de implementación

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Producir un `Monitor-<version>-macos-arm64.zip` firmado ad-hoc, publicarlo desde GitHub Actions y avisar de nuevas versiones sin auto-instalar.

**Architecture:** El Makefile genera el `.app` con la versión del tag, `codesign` lo firma ad-hoc, `ditto` lo comprime y `shasum` produce el checksum. El workflow de macOS se suma al release existente. La app consulta la última release y abre la página; no descarga.

**Tech Stack:** Make, codesign, ditto, shasum, GitHub Actions, NSURLSession, AppKit.

**Spec:** `docs/superpowers/specs/2026-12-11-macos-port-design.md`

## Global Constraints

- macOS 13+, arm64.
- Sin Developer ID ni notarización: se documenta Gatekeeper. No se promete una instalación sin avisos.
- El workflow de Windows y su artefacto no cambian.
- El release de macOS solo se publica en tags `v*`; los PR no publican.
- La actualización solo abre la página de la release; nunca descarga ni ejecuta.
- El checksum del zip se publica junto al artefacto.

## Review Focus

1. `CFBundleShortVersionString` coincide con `Monitor --version` y con el tag.
2. La firma ad-hoc sobrevive al zip y al descomprimir: `codesign --verify --deep --strict` pasa.
3. Un PR no sube artefactos al release; solo el tag lo hace.
4. El chequeo de actualización no descarga nada y un fallo de red no muestra un error persistente.
5. README no afirma que la app está notarizada ni que se instala sin Gatekeeper.

---

### Task 1: Empaquetado versionado

**Files:**
- Modify: `macos/Makefile.macos`
- Modify: `macos/Info.plist`
- Modify: `build-macos.sh` (target `dist`)

**Interfaces:**
- Produce: `build/macos/dist/Monitor-<version>-macos-arm64.zip`
- Produce: `build/macos/dist/SHA256SUMS-macos.txt`
- Consume: `scripts/generate-version.sh`.

- [ ] **Step 1: Añadir targets**

`all` ya genera el bundle. Añadir:

```make
dist: all
    @mkdir -p build/macos/dist
    ditto -c -k --sequesterRsrc --keepParent build/macos/Monitor.app \
        build/macos/dist/Monitor-$(VERSION)-macos-arm64.zip
    cd build/macos/dist && shasum -a 256 Monitor-$(VERSION)-macos-arm64.zip > SHA256SUMS-macos.txt
```

`VERSION` se pasa desde el tag (`VERSION=1.2.3 ./build-macos.sh dist`). El `@VERSION@` de `Info.plist` se sustituye con `sed` en `all`.

- [ ] **Step 2: Verificar**

Run: `VERSION=1.2.3 ./build-macos.sh dist`
Expected: existen el zip y el archivo de checksum; `unzip -l` muestra `Monitor.app/Contents/MacOS/Monitor`.

Run: `./build/macos/Monitor.app/Contents/MacOS/Monitor --version`
Expected: `1.2.3`.

- [ ] **Step 3: Commit**

```bash
git add macos/Makefile.macos macos/Info.plist build-macos.sh
git commit -m "build(macos): versioned app bundle and zip"
```

---

### Task 2: Firma ad-hoc y verificación

**Files:**
- Modify: `macos/Makefile.macos`

**Interfaces:**
- Produce: `codesign --force --deep --sign - build/macos/Monitor.app` antes de comprimir.

- [ ] **Step 1: Firmar en `dist`**

Después de copiar el bundle y antes de `ditto`:

```sh
codesign --force --deep --sign - build/macos/Monitor.app
codesign --verify --deep --strict build/macos/Monitor.app
```

Si `codesign` falla, el target `dist` falla; no se publica un zip sin firma.

- [ ] **Step 2: Verificar tras descomprimir**

Run:
```sh
VERSION=1.2.3 ./build-macos.sh dist
ditto -x -k build/macos/dist/Monitor-1.2.3-macos-arm64.zip /tmp/monitor-zip-test
codesign --verify --deep --strict /tmp/monitor-zip-test/Monitor.app
```
Expected: `codesign` no imprime errores.

- [ ] **Step 3: Commit**

```bash
git add macos/Makefile.macos
git commit -m "build(macos): ad-hoc sign the app bundle"
```

---

### Task 3: CI y release

**Files:**
- Modify: `.github/workflows/macos.yml`
- Modify: `.github/workflows/build.yml` (job `macos` y release)

- [ ] **Step 1: Job de macOS**

En `macos.yml` o `build.yml`, añadir un job `macos` con `runs-on: macos-14`, `VERSION` calculado como en el job de Windows (`GITHUB_REF_NAME` sin `v`), `./build-macos.sh test`, `VERSION=$VERSION ./build-macos.sh dist`, y `upload-artifact` con nombre `Monitor-macos`, ruta `build/macos/dist/*`.

- [ ] **Step 2: Release**

En `build.yml`, el job `release` pasa a `needs: [build, macos]` y descarga el artefacto `Monitor-macos` en `dist/` además del Windows. El paso `softprops/action-gh-release` ya sube `dist/*`; verificar que incluye el zip y `SHA256SUMS-macos.txt`. Mantener `if: startsWith(github.ref, 'refs/tags/v')` y `permissions: contents: write` solo en ese job.

- [ ] **Step 3: Verificar**

En un tag de prueba: el release contiene `Monitor-Setup-*.exe`, `Monitor-<version>-portable.zip`, `Monitor-<version>-macos-arm64.zip` y ambos checksums. En un PR: no hay release ni artefacto publicado.

- [ ] **Step 4: Commit**

```bash
git add .github/workflows/macos.yml .github/workflows/build.yml
git commit -m "ci(macos): build and publish the macOS zip on tags"
```

---

### Task 4: Aviso de actualización

**Files:**
- Create: `src/macos/update_macos.mm`
- Create: `src/macos/update_macos.h`
- Modify: `src/macos/main_macos.mm`

**Interfaces:**
- Produce:

```cpp
namespace macupdate {
struct Available { std::string version, page; };
bool Check(Available& out);  // true si hay una versión más nueva
}
```

- [ ] **Step 1: Implementar**

GET `https://api.github.com/repos/ignaciorevainera/monitor/releases/latest` con `machttp::Send`, `Accept: application/vnd.github+json`, `User-Agent: Monitor/<version>`. Parsear `tag_name` y `html_url` con `NSJSONSerialization`. Comparar con `updates::ParseVersion`/`updates::Newer` (compilar `src/update_core.cpp`); la versión local es `appversion::text`. Cualquier error de red o JSON devuelve `false`.

- [ ] **Step 2: Conectar el menú**

Al arrancar, a los 10 s, lanzar el chequeo en background. Si hay actualización, el menú muestra `Actualización disponible: vX`; al pulsarlo, `[[NSWorkspace sharedWorkspace] openURL:...]`. Si no, `Buscar actualizaciones…` hace el chequeo manual y muestra `Estás al día` en un `NSAlert`. No descargar ni ejecutar nada.

- [ ] **Step 3: Verificar**

Run: `./build/macos/Monitor.app/Contents/MacOS/Monitor --help`
Expected: compila y arranca.

En el Mac: con la última release, el menú dice `Estás al día`; con una release más nueva, muestra el aviso y abre la página.

- [ ] **Step 4: Commit**

```bash
git add src/macos/update_macos.mm src/macos/update_macos.h src/macos/main_macos.mm
git commit -m "feat(macos): notify about newer releases"
```

---

### Task 5: Documentación

**Files:**
- Modify: `README.md`
- Modify: `CONTRIBUTING.md`
- Modify: `docs/releasing.md`

- [ ] **Step 1: README**

Añadir `## macOS (Apple Silicon)` con:
- requisitos: macOS 13+, Mac arm64;
- build: `./build-macos.sh`, `./build-macos.sh test`, `VERSION=... ./build-macos.sh dist`;
- instalación: descomprimir el zip y mover `Monitor.app` a `/Applications`;
- Gatekeeper: clic derecho → `Abrir`, o `xattr -dr com.apple.quarantine Monitor.app`;
- permisos: notificaciones; Bluetooth para RFCOMM;
- limitaciones: Phone Link, XInput, HeadsetControl, Fast Pair separado, GPU temp/VRAM/SSD temp;
- inicio al arrancar requiere `/Applications`.

- [ ] **Step 2: CONTRIBUTING**

Añadir una sección corta: `src/macos/` es la capa de plataforma; los drivers portables viven en `src/drivers/`; no agregar APIs de Windows a los headers compartidos; correr `./build-macos.sh test` en macOS.

- [ ] **Step 3: releasing.md**

Añadir: el tag publica también `Monitor-<version>-macos-arm64.zip` y `SHA256SUMS-macos.txt`; no hay auto-update en macOS; la firma es ad-hoc y Gatekeeper lo avisa.

- [ ] **Step 4: Verificar**

Run: `grep -n "macOS" README.md CONTRIBUTING.md docs/releasing.md`
Expected: las tres secciones existen y no prometen notarización.

- [ ] **Step 5: Commit**

```bash
git add README.md CONTRIBUTING.md docs/releasing.md
git commit -m "docs(macos): build, install and release notes"
```

---

## Self-review

- Cobertura: bundle versionado (Task 1), firma (Task 2), CI/release (Task 3), aviso de actualización (Task 4), documentación (Task 5).
- No hay auto-update ni descarga; coherente con la firma ad-hoc.
- El artefacto de Windows no cambia.
- La versión del bundle y la del binario salen de la misma variable.
