# Ventanas de uso AI por proveedor — Diseño

**Fecha:** 2026-12-10
**Estado:** propuesto; nada implementado.

## Intención y por qué

Monitor ya muestra el uso de OpenCode Go (5 h / semanal / mensual) y el semanal de Antigravity Gemini. La suscripción Google AI Pro de Antigravity también expone la ventana de 5 h de Gemini y un pool separado **Claude/GPT** con sus propias ventanas de 5 h y semanal. El usuario quiere ver cada ventana por separado y elegir, por proveedor, cuál mostrar en la franja.

## Objetivos

- Tres métricas AI: **OpenCode**, **Antigravity Gemini** y **Antigravity Claude/GPT**.
- Cada una con su logo, su tooltip por ventana y un selector `Todos` / `5 h` / `Semanal` / `Mensual` (solo las ventanas que existan).
- Un ítem por proveedor en la franja: máximo 3, sin explotar el ancho.
- Reusar el modelo, el formato, la severidad y el hilo cancelable existentes.

## No objetivos

- Límites de una suscripción Anthropic/Claude Code ajena a Antigravity.
- Mostrar un ítem separado por ventana (7 ítems).
- Alertas o historial para estas métricas.
- Cuota por modelo individual (Opus, Sonnet, GPT-x): solo los pools que devuelve Antigravity.

## Anti-objetivos

- Mostrar el pool Claude/GPT como si fuera Gemini (o al revés).
- Convertir un bucket ausente en `0 %`: ausente es `--`, agotado es `100 %`.
- Romper el ajuste existente de OpenCode (`Monthly only` guardado como `1`).

## Restricciones

- C++17, MinGW-w64, sin dependencias nuevas; WinHTTP y Credential Manager como ya está.
- Tokens: read-only, refresh en memoria, `SecureZeroMemory`; nada de tokens en logs.
- Strings visibles con `T()`/`TF()` y traducción en `lang/es.txt`.
- Nuevas métricas ocultas por defecto.
- Config vieja (10 bytes) debe seguir cargando y dejar el slot nuevo en `Hidden`.

## Enfoques considerados

1. **Un ítem por ventana** (`OC5`, `OCW`, `AG5`, `AGW`, `CG5`, `CGW`): se lee de un vistazo, pero satura la franja y multiplica las fases de degradación. Descartado.
2. **Solo `Todos`, sin selector**: mínimo cambio, pero no permite priorizar una ventana. Descartado por el usuario.
3. **Selector por proveedor (elegido)**: un ítem por proveedor; el menú decide qué ventana muestra o `Todos`. Reusa el patrón del submenú de OpenCode.

## Diseño elegido

### Modelo unificado

- `AiUsage` pasa a representar cualquier proveedor: `meter[0]=5 h`, `meter[1]=semanal`, `meter[2]=mensual`; `percent = -1` significa ventana ausente.
- `AiDisplay` conserva los valores guardados: `All=0`, `Monthly=1` (el viejo `MonthlyOnly`), y agrega `FiveHour=2`, `Weekly=3`.
- `FormatAiUsage`/`AiPercent`/`AiSeverity` ignoran ventanas ausentes. En `All`, el texto une solo las presentes (`20/40` o `20/40/60`).

### Antigravity

- `ParseAntigravityQuota(json, AiUsage& gemini, AiUsage& claudeGpt)` llena dos `AiUsage` desde la misma respuesta, clasificando por grupo (`Gemini` vs `Claude/GPT`) y por bucket (`-5h`, `-weekly`).
- `FetchAntigravityUsage(AiUsage& gemini, AiUsage& claudeGpt)` y `AntigravitySnapshot(...)` con la misma firma doble; el worker cachea ambos.
- `remainingFraction` ausente o `disabled` ⇒ 100 % usado; `resetTime` vacío ⇒ tooltip sin hora.
- Se elimina `AntigravityUsage` y su formato propio.

### Métricas y UI

- Nueva `Id::AntigravityClaudeUsage`, `kCount = 11`, default `Hidden`.
- `WidgetItem` reemplaza los booleanos de logo por `enum class Logo { None, OpenCode, Antigravity, Claude }` (elimina el cast entre structs `Sprite`).
- Tres logos: OpenCode (existente), Antigravity (existente) y Claude (nuevo, desde `claude-mono.svg`, tinta negra/blanca según tema).
- El logo de Claude identifica el pool **Claude and GPT models**; el tooltip lo aclara.
- Títulos: `OpenCode usage`, `Antigravity usage`, `Antigravity Claude/GPT usage`.
- Etiquetas de franja: `OC`, `AG`, `CG`; palabras: `AI`, `AGY`, `CLAUDE`.

### Ajustes y menú

- Registro por métrica: `OpenCodeDisplay` (existente), `AntigravityDisplay`, `AntigravityClaudeDisplay`; default `All`.
- Un submenú `… shows` por métrica con radios `All periods` / `5-hour only` / `Weekly only` / `Monthly only` (Mensual solo OpenCode).
- IDs de comando genéricos por índice de métrica y elección.

## Riesgos

- El endpoint interno puede cambiar buckets o dejar de mandar el grupo 3p; la métrica queda en `--` con motivo en el tooltip.
- El pool Claude/GPT no trae `resetTime` hasta que se usa; el tooltip omite la hora.
- Sumar un tercer ítem AI aumenta el ancho; ambos nuevos nacen ocultos y el usuario decide.

## Lo que queda al builder

Firmas, tests y pasos exactos: `docs/superpowers/plans/2026-12-10-ai-usage-windows.md`.