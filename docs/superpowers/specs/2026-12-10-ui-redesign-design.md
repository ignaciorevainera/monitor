# UI propia (kit, ventana de configuración, menú e historial) — Diseño

**Fecha:** 2026-12-10
**Estado:** propuesto; nada implementado.

## Intención y por qué

Monitor vive hoy en un menú contextual nativo de Windows con decenas de ítems anidados. El usuario quiere una app con identidad propia, al estilo ShareX: una **ventana principal de configuración** que centralice todo y guarde por sección al pulsar Guardar, un **menú contextual simple** dibujado por la app, y el **historial de batería rediseñado** con el mismo lenguaje visual.

## Objetivos

- Ventana principal con barra lateral y secciones (General, Apariencia, Métricas, Alertas, Dispositivos, Actualizaciones, Acerca de), guardando cada cambio en el momento.
- Menú contextual propio, dibujado por la app: Abrir Monitor, Historial de batería, Actualizar ahora, Administrador de tareas, Salir.
- Historial de batería rediseñado: selector de dispositivo, pestañas 24 h/7 d/30 d, gráfico con relleno, tooltip y tarjetas de estadísticas.
- Controles **totalmente dibujados** por la app, con navegación por teclado.
- Reusar los setters y comandos existentes; no reescribir la lógica de guardado.

## No objetivos

- Búsqueda dentro de la configuración (backlog).
- Atajos de teclado globales o acciones rápidas tipo ShareX.
- Soporte de lector de pantalla (UIA) en esta etapa; queda como follow-up explícito.
- Temas por color personalizado: solo claro/oscuro del sistema; el acento se elige entre presets o el del sistema (ver Lenguaje visual).
- Rediseñar el widget de la taskbar o sus tooltips.

## Anti-objetivos

- Perder opciones al mover la configuración al menú nuevo.
- Cambiar el comportamiento del clic izquierdo sobre el widget: sigue abriendo el Administrador de tareas.
- Bloquear la app si la ventana de configuración falla: el menú y el widget deben seguir funcionando.
- Introducir dependencias nuevas.

## Restricciones

- C++17, Win32, GDI con doble buffer; cero dependencias nuevas.
- DPI por monitor (`GetDpiForWindow`), claro/oscuro según `AppsUseLightTheme`.
- Textos con `T()`/`TF()`; traducciones en `lang/es.txt` y `_template.txt`.
- No tocar `src/linux/`.
- Guardado inmediato con los mismos valores de registro actuales (compatibilidad total).

## Lenguaje visual

- Ventana: `WS_OVERLAPPEDWINDOW` con barra de título nativa en modo oscuro (`DWMWA_USE_IMMERSIVE_DARK_MODE`), contenido dibujado.
- Menú: ventana `WS_POPUP` con esquinas redondeadas 10 px, sombra, borde 1 px.
- Paleta oscura: fondo `#1B1B1F`, barra lateral `#202024`, superficie `#26262B`, borde `#34343A`, texto `#F2F2F3`, apagado `#9A9AA2`, hover `#303036`, peligro `#E5484D`.
- Paleta clara: fondo `#F4F5F7`, barra lateral `#FFFFFF`, superficie `#FFFFFF`, borde `#E1E3E8`, texto `#1B1B1F`, apagado `#6B6F76`, hover `#ECEEF2`, peligro `#C62F35`.
- Tipografía Segoe UI Variable Text: título 20, sección 14 semibold, cuerpo 13, caption 11; DPI escalado.
- **Acento** (registro `AccentChoice` DWORD; si falta, Rosa): presets Rosa `#E91E63`/`#C2185B` (default), Azul `#4F8CFF`/`#0F6CBD`, Violeta `#8B5CF6`/`#7C3AED`, Verde `#2FBF71`/`#1E9E57`, Naranja `#F2994A`/`#D97706`, Rojo `#E5484D`/`#C62F35`, y **Sistema** (`DwmGetColorizationColor`, cargado dinámico). Solo en toggle activo, ítem seleccionado, foco, punto de cambios sin guardar y Guardar.
- **Guardado por sección:** la ventana trabaja sobre un borrador; sin tocar registro ni franja hasta Guardar. Botones Guardar/Descartar por sección, punto de acento en la sidebar si hay cambios sin guardar, y diálogo Guardar todo/Descartar/Cancelar al cerrar con cambios.
- **Forma plana:** secciones sin tarjetas contenedoras, separadas por líneas finas; la sidebar lleva icono Fluent por sección y el seleccionado se rellena con el acento.
- Medidas: barra lateral 220 px (icono de 16 px por sección), ítem 36 px, padding 24, controles radio 8 y popup 10, fila 40, toggle 40x22 con perilla 16.

## Arquitectura

`src/ui/`:

- `theme.h/.cpp`: paleta, tema del sistema, escala DPI, fuentes.
- `canvas.h/.cpp`: DC en memoria, texto, glifo Fluent, rectángulos redondeados, líneas, clip.
- `window.h/.cpp`: ventana con paint delegado, doble buffer, esquinas redondeadas y arrastre.
- `rows.h/.cpp`: modelo de fila (toggle, radio, opción, acción, encabezado), dibujo y hit-testing.
- `settings_host.h`: interfaz que `main.cpp` implementa para leer/escribir ajustes y operar dispositivos.
- `settings_window.h/.cpp`: ventana principal y secciones.
- `menu.h/.cpp` (entrega B): modelo y popup del menú.
- `history_window.h/.cpp` (entrega C): historial rediseñado.

`main.cpp` conserva los setters y expone un `SettingsHost` que los llama; la UI no toca el registro directamente y solo aplica al guardar una sección (`ApplySection`).

## Entregas

- **A — Kit + ventana de configuración:** `src/ui/theme|canvas|window|rows`, host, ventana con todas las secciones y guardado por sección, menú nativo reducido a acciones simples.
- **B — Menú contextual propio:** reemplaza `TrackPopupMenu` en widget y bandeja; mismas acciones simples.
- **C — Historial rediseñado:** usa el kit; conserva el modelo de datos de `battery_history`.

Cada entrega deja software funcionando y verificable por separado.

## Riesgos

- Accesibilidad: sin UIA, un lector de pantalla no verá la UI nueva; se mitiga con teclado completo y se agenda UIA.
- GDI y DPI: texto borroso si no se usan fuentes por DPI; se centraliza en `theme`.
- Regresión de opciones: el host debe cubrir todas las que hoy viven en el menú; la lista se enumera en el plan A.
- La ventana de configuración no debe bloquear la app: si falla su creación, el menú y el widget siguen.

## Lo que queda al builder

Firmas, tareas y tests: `docs/superpowers/plans/2026-12-10-ui-a-kit-settings.md`, `...-ui-b-menu.md`, `...-ui-c-history.md`.