# Uso semanal de Antigravity — Diseño

**Fecha:** 2026-12-10
**Estado:** aprobado para planificar; nada implementado todavía.

## Intención y por qué

Monitor ya muestra el uso de OpenCode Go en la franja de la taskbar. El usuario paga Google AI Pro y esa misma cuota la consumen la app Antigravity y el CLI `agy`. Quiere ver el **uso semanal** en Monitor, sin abrir Antigravity ni depender de Herdr. Con el semanal alcanza: no hace falta la ventana de 5 h ni el pool de Claude/GPT.

## Objetivos

- Mostrar el porcentaje semanal usado de los modelos Gemini de Antigravity como una métrica más (barra, bandeja u oculta; por defecto oculta).
- Funcionar con Antigravity cerrado, sin procesos en segundo plano ni tareas programadas.
- Reutilizar la infraestructura existente: hilo cancelable, snapshot, severidad por color, tooltip e i18n.
- No agregar dependencias ni requerir admin.

## No objetivos

- Ventana de 5 h, pool Claude/GPT, allowance Argon.
- Alertas, historial o gráfico para esta métrica.
- Logo de marca propio (se usa un glifo Fluent).
- Iniciar sesión desde Monitor (se lee la sesión que ya existe).
- Linux: el build de Linux no compila estos archivos y la métrica queda fuera.
- Firma Authenticode, updater y demás backlog de Etapa 6.

## Anti-objetivos

- Guardar, escribir o loguear tokens.
- Modificar la credencial de Antigravity o rotarla.
- Spawnear `agy`, Antigravity o Herdr.
- Mostrar un número cuando el dato no es de Gemini (p. ej. tomar `3p-weekly` como si fuera Gemini).

## Restricciones

- C++17, MinGW-w64, sin librerías externas; HTTP con WinHTTP.
- GUI sin elevación.
- Lectura read-only del Credential Manager; refresh de OAuth solo en memoria (`SecureZeroMemory` al descartar).
- Strings visibles pasan por `T()`/`TF()`; traducción española en `lang/es.txt`.
- Nuevos archivos en `src/metrics/`; `build.bat` y el `Makefile` ya toman el wildcard.

## Enfoques considerados

1. **Loopback + CSRF del language server** (lo que hace un plugin de Herdr): requiere Antigravity abierto, leer `--csrf_token` del proceso y pegarle a un puerto local. Descartado: frágil, y el usuario pidió explícitamente no depender de tener Antigravity corriendo.
2. **Credencial local + API Cloud Code** (elegido): leer la entrada `gemini:antigravity` del Credential Manager, refrescar el access token en memoria si venció, y consultar `loadCodeAssist` → `fetchAvailableModels` → `retrieveUserQuotaSummary` en `daily-cloudcode-pa.googleapis.com`.
3. **Invocar el CLI `agy` o parsear la statusline de otro plugin**: descartado por depender de un binario externo y de formatos ajenos.
4. **Reusar el ítem de OpenCode** con un proveedor intercambiable: descartado; mezcla dos cuentas y dos significados de porcentaje en una sola métrica.

## Diseño elegido

- Métrica nueva `Id::AntigravityUsage`, última del enum, por defecto `Hidden`. UID de bandeja `0x2009`.
- `AntigravityUsage { weeklyPercent (usado 0..100, -1 desconocido), resetsAt, ok, error }`.
- Módulo partido en dos: `antigravity_usage_model.cpp` (parseo/formato puro, testeable) y `antigravity_usage.cpp` (Credential Manager + WinHTTP + worker).
- Hilo propio, mismo patrón que OpenCode: fetch cada 5 minutos, evento de despertar, request abortable al salir.
- Secuencia HTTP validada: `loadCodeAssist` (proyecto + tier), `fetchAvailableModels` (necesario para que la cuota no venga vacía; cuerpo descartado), `retrieveUserQuotaSummary`. User-Agent fijado a las versiones de referencia; sin él Google devuelve solo el pool 3p.
- Porcentaje: `usado = round((1 - remainingFraction) * 100)`. Bucket deshabilitado o `remainingFraction` omitido (proto3 lo omite en 0) ⇒ 100 % usado.
- Si no aparece un bucket semanal de Gemini, la métrica queda en `--` con error de parseo; nunca muestra 0 % falso.
- Errores: sin credencial ⇒ `NoToken`; refresh rechazado o 401 ⇒ `Unauthorized`; 403 ⇒ `Forbidden`; 429 ⇒ `RateLimited`; red/JSON ⇒ `Network`/`Parse`.
- UI: glifo Fluent, etiqueta `AG`, palabra `AGY`; tooltip "Antigravity usage: Weekly 28% (resets …)". El color por uso reutiliza el toggle existente `Color by usage` de OpenCode.
- Diagnóstico: `Monitor.exe --ag-usage` imprime porcentaje y reset (nunca tokens) y sale.

## Evidencia de validación (spike del 2026-12-10)

Con Antigravity cerrado (`antigravityProcesses=0`): lectura de `gemini:antigravity` OK (610 bytes), refresh OAuth OK, `loadCodeAssist` devolvió tier **Google AI Pro** y proyecto, y `retrieveUserQuotaSummary` devolvió `gemini-weekly` con `remainingFraction=0.71854556` y reset `2026-12-13T20:23:23Z` (28 % usado). Confirmado que no depende de ningún proceso local.

## Riesgos

- Endpoint interno no documentado: Google puede cambiar buckets o exigir User-Agents más nuevos. Mitigación: parseo por grupo/ventana además del id, y errores visibles en tooltip.
- La credencial solo se renueva al abrir `agy`; si se revoca, la métrica queda en error hasta el próximo login.
- Duplicar el secreto OAuth embebido de Antigravity es inherente al protocolo; es un cliente instalado, no un secreto de servidor.

## Lo que queda al builder

Nombres exactos, tests y pasos: ver `docs/superpowers/plans/2026-12-10-antigravity-weekly-usage.md`.
