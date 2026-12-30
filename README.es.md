# FabStyle en tu idioma, en tu PC, Mac y Steam Deck

[English](README.md) · [Deutsch](README.de.md) · **Español** · [Français](README.fr.md) · [Italiano](README.it.md) · [Português](README.pt.md)

[![Apóyame en Ko-fi](https://img.shields.io/badge/Ko--fi-support%20the%20project-FF5E5B?logo=ko-fi&logoColor=white)](https://ko-fi.com/gomualbe)
[![Última versión](https://img.shields.io/github/v/release/gomualbe/restyle-3d?include_prereleases&label=descargar)](https://github.com/gomualbe/restyle-3d/releases)

**restyle-3d** te permite jugar a **FabStyle** (Nintendo 3DS, publicado solo en Japón) en Windows, macOS
y Linux, en inglés, alemán, español, francés, italiano o portugués. Usa tu propia copia del juego, abre el launcher, elige un idioma y a jugar.

> **¿Te gusta el proyecto?** Es gratuito y lo hago en mi tiempo libre. Un café en
> [Ko-fi](https://ko-fi.com/gomualbe) ayuda a mantenerlo. ¡Gracias a [quienes nos apoyan](SUPPORTERS.md)!

## Lo que incluye

- **El juego completo en seis idiomas** (inglés, alemán, español, francés, italiano, portugués de Brasil): diálogos, menús, nombres, el glosario, botones y etiquetas, nombres de los meses.
- **Subtítulos** en el mismo idioma en los vídeos y las escenas con voz.
- **Configuración con un clic**: el launcher comprueba tu copia y escribe la traducción. No hace falta descargar nada más.
- **Una sola ventana**: menú, ajustes, controles, estados guardados y el juego en sí, en tu idioma. Teclado, ratón, táctil y mandos.
- **Vídeos fluidos**: el código del juego se compila una vez para tu ordenador (unos minutos, opcional).
- **Windows x64**, **macOS en Apple Silicon** (macOS 12 o posterior), **Linux x64** y **Steam Deck** (AppImage).
- El japonés original también está en la lista.

Necesitas tu propio dump **descifrado** del cartucho japonés (CTR-P-AFVJ, `.3ds` o `.cci`). No se incluye ningún dato del juego.

## Jugadores

### Windows

1. Descarga `FabStyle-v<version>-Windows-x64.zip` desde la
   [página de Releases](https://github.com/gomualbe/restyle-3d/releases) y descomprímelo donde quieras.
2. Abre `FabStyle.exe`.
3. Elige tu dump, selecciona un idioma de la lista, confirma y pulsa **Jugar**.

Eso es todo. Los controles y la solución de problemas están en `README.txt` dentro del zip.

### macOS (Apple Silicon)

1. Descarga `FabStyle-v<version>-macOS-arm64.zip` desde la
   [página de Releases](https://github.com/gomualbe/restyle-3d/releases) y descomprímelo.
2. FabStyle no está notarizado, así que macOS lo bloquea la primera vez. En Terminal ejecuta
   `xattr -dr com.apple.quarantine ` seguido de la ruta a `FabStyle.app` (arrastra la app a la
   ventana), o usa **Abrir de todas formas** en Ajustes del Sistema > Privacidad y seguridad.
3. Abre `FabStyle.app` y sigue los mismos pasos que en Windows.

Los datos, las partidas guardadas y los registros están en `~/Library/Application Support/FabStyle/`.

### Linux (x64) y Steam Deck

1. Descarga `FabStyle-v<version>-Linux-x64.AppImage` desde la
   [página de Releases](https://github.com/gomualbe/restyle-3d/releases) y dale permisos de ejecución
   (Propiedades, o `chmod +x`).
2. Ábrelo y sigue los mismos pasos que en Windows.

En un **Steam Deck** haz esto en modo escritorio, incluida la configuración, y luego añade el AppImage a Steam como juego que no es de Steam: a partir de ahí se inicia también en modo juego.

Necesita glibc 2.35 o posterior (SteamOS 3, Ubuntu 22.04, Debian 12, Fedora 36 o más reciente) y la biblioteca ALSA. Los mismos archivos también están en un zip. Los datos, las partidas guardadas y los registros están en `~/.local/share/fabstyle/`. La versión para Linux es nueva: por favor, avisa de cualquier problema.

### RecompLauncher

FabStyle también se puede instalar desde [RecompLauncher](https://recomplauncher.com): cada paquete incluye
`recomplauncher.json`. Marca un idioma durante la configuración y deja **Vídeos fluidos** activado para compilar su código en ese momento. «Jugar» abre el juego directamente; sus ajustes están en la página del juego.

### Vídeos fluidos

Tras la configuración, FabStyle ofrece compilar una vez el código del juego con el
[3dsrecomp](https://github.com/fearkov/3dsrecomp) incluido (MIT): unos cuatro minutos en Windows (con un compilador C llvm-mingw reducido) o uno en un Mac (con las Herramientas de línea de comandos de Apple, que ofrece instalar). En Linux el compilador ([Zig](https://ziglang.org)) está incluido. Los vídeos se reproducen entonces unas diez veces más rápido. Puedes omitirlo; el juego funciona igualmente.

## Versiones

| Versión | Novedades |
|---------|------------|
| **v0.5.2** | Desde el launcher se puede apoyar el proyecto: un recuadro de Ko-fi con código QR. README en seis idiomas. |
| v0.5.1 | RecompLauncher: «Jugar» abre el juego directamente, los ajustes y los vídeos fluidos están en el launcher, y el AppImage funciona con él. |
| v0.5.0 | Menú y juego en una sola ventana, página de controles, estados guardados, todo en tu idioma; AppImage para Linux y Steam Deck. |
| v0.4.5 | Alemán, español, francés y portugués brasileño. |
| v0.4.1 | Italiano, una lista de idiomas en el launcher, una primera versión para Linux, entradas del glosario bajo la letra correcta, un centenar de correcciones en inglés. |
| v0.4.0 | Nuestra propia traducción al inglés, incluida (sin descarga, sin parches de terceros), subtítulos en inglés, nombres de los meses, menú de sonido en inglés. |
| v0.3.3 | macOS en Apple Silicon. |
| v0.3.2 | Vídeos fluidos generados automáticamente tras la instalación. |
| v0.3.1 | Primera versión estable. |
| v0.3.0 | Primera versión jugable, con el emulador [Zakuro](https://github.com/fearkov/zakuro) (v0.2.33, MIT). |

Todas las descargas: https://github.com/gomualbe/restyle-3d/releases

## Créditos

- **[Zakuro](https://github.com/fearkov/zakuro)** de fearkov (MIT) ejecuta el juego. La v0.2.33 está dentro
  de nuestro programa, con pequeños parches nuestros para los subtítulos y los menús (`packaging/zakuro/`).
- **[3dsrecomp](https://github.com/fearkov/3dsrecomp)** de fearkov (MIT) genera el código de los vídeos fluidos.
- **El texto en inglés** se tradujo con Claude y se corrigió a mano. Los subtítulos se transcribieron
  del audio del juego con whisper.cpp y se tradujeron del mismo modo.
- **El texto en italiano** se tradujo automáticamente con un modelo Qwen local, después se corrigió con Claude y a
  mano. No lo ha leído completo ninguna persona: si encuentras un error, abre una issue.
- **Los textos en alemán, español, francés y portugués** se tradujeron desde nuestro inglés con Claude y, en parte, con un modelo Qwen local corregido con Claude, por el sentido
  y ajustándose al espacio en pantalla. Tampoco los ha leído completos ninguna persona: las correcciones son bienvenidas.
- **Gracias a No-Check9467**, cuyo [parche en inglés](https://github.com/No-Check9467/FabStyle-English)
  sirvió como lista de comprobación de lo que había que traducir. No se usa ninguno de sus textos ni imágenes.
- FabStyle es (c) 2011 KOEI TECMO GAMES. Este proyecto no está afiliado a ellos ni a Nintendo.

Nuestro propio runtime de recompilación estática, que algún día sustituirá al emulador, está en desarrollo.
restyle-3d tiene licencia MIT; el repositorio no contiene datos del juego ni código generado.
