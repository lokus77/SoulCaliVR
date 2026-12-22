<p align="center"><img src="docs/portada.jpg" width="100%" alt="SoulCalibur VR"></p>

# SoulCaliVR

**Soulcalibur** (Dreamcast, Europa, Namco 1999) como juego nativo de PC, y en **realidad virtual**
(PCVR, OpenXR). Por LoKuS.

**Basado en [soulcalibur-recomp](https://github.com/danielgomesvieira2000/soulcalibur-recomp), de Daniel Gomes Vieira**, el port
nativo de la versión USA. SoulCaliVR parte de él y añade la versión europea en español y el modo VR.

El código del juego se recompila de SH-4 a C++ con
[dreamcomp](https://github.com/danielgomesvieira2000/dreamcomp), y los gráficos, el sonido y el
lector de la Dreamcast funcionan alrededor como código nativo.

*English: based on [soulcalibur-recomp](https://github.com/danielgomesvieira2000/soulcalibur-recomp) by Daniel Gomes Vieira. A native PC and PCVR (OpenXR) port of Soulcalibur (Dreamcast, Europe), by static
recompilation. You need your own disc image, T1401D V1.001. The game and the launcher speak English
too: Ajustes > General > Idioma, and `language = "English"` in `soulcalibur_eu.toml`. VR controls:
[picture in English](docs/controls-vr-en.png).*

**Descarga:** [Releases](../../releases).

[Cómo jugar](#cómo-jugar) · [Realidad virtual](#realidad-virtual-pcvr) · [Mandos](#mandos-vr) ·
[Teclado](#teclado-y-mando-en-el-monitor) · [Texturas HD](#texturas-hd) ·
[Limitaciones](#limitaciones-conocidas) · [Novedades](#novedades) ·
[Compilar](#compilar-windows-x64)

## Necesitas tu propio disco

Este repositorio no contiene imágenes de disco, música, texturas ni ningún otro archivo del juego.
El programa lee tu imagen al arrancar y comprueba que es exactamente esta versión:

| | |
|---|---|
| Juego | Soulcalibur para Dreamcast, versión europea (PAL) |
| Código de producto | T1401D |
| Versión | V1.001 |
| Idiomas | inglés, francés, alemán y español |
| Archivo | `Soulcalibur (Europe) (EnFrDeEs).chd`, o en `.cue` / `.gdi` |
| SHA-1 del ejecutable de arranque | `f3383ce4e23b399662933931c73f3665c47d3eec` |

El nombre del archivo da igual. La versión USA u otras no sirven con este exe.

## Qué tiene

- **VR Nativo:** de pie junto al ring, todo a tamaño real, y puedes mirar alrededor.
- **Cine 3D:** una pantalla virtual con el combate en profundidad. También hay pantalla plana.
- Imagen a los Hz del visor (72, 80, 90 o 120); el juego sigue a 60.
- Mandos de Quest y Pico con botones configurables, vibración y el menú dentro del visor.
- Launcher y menús en castellano. El juego, en español, inglés, francés o alemán.
- Resolución interna hasta 4x, y texturas HD con los packs de Flycast.
- También se juega en el monitor, con teclado o mando.

## Requisitos

- Windows 10/11 x64 y una tarjeta gráfica con Vulkan.
- Si Windows dice que falta `MSVCP140.dll` o `VCRUNTIME140.dll`, instala
  [Microsoft Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).
- Para VR, un visor con runtime OpenXR. Sin visor conectado, se juega en el monitor.

## Cómo jugar

1. Descomprime la carpeta donde quieras (que se pueda escribir en ella).
2. Abre `SoulCaliVR.exe`.
3. **Cargar juego** y elige tu imagen del disco (`.chd`, `.cue` o `.gdi`).
4. **Jugar**.

**Idioma.** Los textos del juego salen en español; se cambian en `soulcalibur_eu.toml`, línea
`language = "Spanish"` (`English`, `French`, `German` o `Spanish`). Los menús del lanzador, en
Ajustes > General > Idioma.

## Realidad virtual (PCVR)

Para visores de PC con OpenXR: Quest o Pico por Virtual Desktop (runtime VDXR), Quest Link,
SteamVR... Conecta el visor al PC antes de arrancar.

1. En el lanzador (se ve en el monitor): Ajustes > VR > Modo VR, elige uno y **Aplicar**.
2. **Jugar**. El juego aparece en el visor; el monitor sigue mostrando la imagen normal.

| Modo | Qué hace |
|---|---|
| VR Nativo | Estás de pie junto al ring, todo a tamaño real, y puedes mirar alrededor. Los menús, la selección de personaje y los vídeos siguen en la pantalla. |
| Cine 3D | Una pantalla virtual con el combate en profundidad. |
| Pantalla plana | La imagen normal en una pantalla virtual. |

**Tu sitio** (VR Nativo) elige cómo te mueves: "Sigue la cámara" (por defecto) se desliza con la
cámara del juego; "Fijo" deja el ring quieto y te cambia de sitio de golpe. Si te mareas, prueba
"Fijo" o el modo Cine 3D.

**Fluidez** (Ajustes > VR): "La del visor" (por defecto) dibuja una imagen por cada refresco del
visor, a los Hz que tengas puestos en Virtual Desktop: 72, 80, 90 o 120. El juego sigue a 60. Los
botones responden unos 20-30 ms más tarde; si lo notas, elige "60 por segundo". Se cambia al momento.

### Mandos VR

<p align="center"><img src="docs/controles-vr.png" width="100%" alt="Controles de los mandos VR; están todos en la tabla siguiente"></p>

| Mando | Acción | Dreamcast |
|---|---|---|
| Stick izquierdo | Moverse | Cruceta y stick |
| A derecho | Ataque horizontal; aceptar en los menús | X |
| B derecho | Ataque vertical | Y |
| Gatillo derecho | Patada; volver en los menús | B |
| Grip derecho | Bloquear | A |
| X izquierdo | Ataque especial (carga, A+B+K) | Gatillo R |
| Y izquierdo | Bloquear | Gatillo L |
| Botón de menú izquierdo, o toque corto del stick izquierdo | Opciones / empezar partida | Start |
| Stick izquierdo **mantenido** | Abre o cierra el menú dentro del visor; el juego espera | |
| Stick derecho, en VR Nativo | Arriba/abajo, altura; izquierda/derecha, cerca o lejos | |
| Stick derecho, en los modos de pantalla | Arriba/abajo, tamaño; izquierda/derecha, distancia | |
| Clic del stick derecho | Recentrar | |

**Menú dentro del visor:** A selecciona, B cierra y los gatillos cambian de pestaña. En la pestaña VR
se ajustan profundidad, tamaño y distancia al momento, y se recuerdan.

**Cambiar los botones:** en ese menú, Controles > Editar perfil, A sobre una casilla y luego el botón
que quieras. Se guarda al momento. Valen para el TYPE A del Controller Setup del juego, el que trae
por defecto.

**Vibración:** viene desactivada en el propio juego. Actívala una vez en Options > Controller Setup >
Vibration ON y vuelve al menú principal: el juego la guarda en la tarjeta de memoria. Vibra al
recibir golpes y también al darlos. La fuerza se regula en Ajustes > General.

## Teclado y mando en el monitor

| Tecla | Acción |
|---|---|
| Flechas | Cruceta |
| Z X A S | A B X Y |
| Intro | Start |
| Q W | Gatillos |
| F1 | Editor de HUD |
| F10 | FPS |
| F11 | Captura de fotograma |
| F12 | Captura de pantalla |

Se cambian en Controles, también con mando: elige el teclado o el mando en el selector de abajo.

## Texturas HD

Pack: [Google Drive](https://drive.google.com/open?id=1ayrOLUq1gvSUHmjYZzVGlnHsRlaNnzOO). Copia sus
archivos en `textures\`, junto al exe, y déjalo activado en Ajustes > Mods, que dice cuántas texturas
ha encontrado. Se aplica al arrancar el juego.

Sirven los packs del emulador Flycast tal cual (`10007772.jpg`, `1003aef4.png`...) y los hechos para
dreamcomp. Un pack de la versión USA (T1401N) sirve solo en parte: con el que se probó cambian los
luchadores y el escenario vistos, pero no muchos textos ni fondos de menú. Al entrar en una escena se
ven un momento las texturas originales y puede haber algún tirón breve mientras carga.

## Partidas, ajustes y registro

Es portable: todo se guarda junto al exe.

| Archivo | Qué guarda |
|---|---|
| `vmu_a1.bin` | Tarjeta de memoria: tus partidas. Cópialo para tener una copia de seguridad |
| `settings.ini` | Ajustes y ruta del disco |
| `bindings.txt` | Controles |
| `pipeline_cache.bin` | Caché de gráficos |
| `mods\`, `textures\` | Mods y texturas HD, si los usas |
| `log.txt`, `log-prev.txt` | Registro de esta vez y de la anterior, al abrir con doble clic. Si algo falla, mira ahí |

Para quitar el registro: `log = false` en `settings.ini`.

**Desde una versión anterior:** copia `vmu_a1.bin` y `settings.ini` a la carpeta nueva, y mueve también
`textures\` si la usas. El exe se llamaba antes `soulcalibur-eu-recomp.exe`; ese ya no hace falta.

## Limitaciones conocidas

- Sin modo panorámico (16:9) en esta versión europea.
- Probado en un solo PC y con un único visor, por Virtual Desktop (VDXR).
- VR: el lanzador se ve solo en el monitor, y los vídeos se ven planos.
- VR Nativo: si giras mucho la cabeza o miras atrás hay zonas negras (el juego no envía esa parte del
  escenario). Solo se han revisado algunos escenarios.
- VR Nativo: en el templo de Sophitia hay más neblina que en el juego normal.
- No se ha probado una partida completa de principio a fin.

El detalle técnico de la VR está en [dreamcomp/docs/VR.md](dreamcomp/docs/VR.md).

## Novedades

**0.3.3**
- El proyecto se llama ahora SoulCaliVR, y el programa, `SoulCaliVR.exe`.
- Arreglado en VR Nativo: caras, pelo y hombros se veían rotos.
- VR a 72, 80, 90 o 120 Hz, según el visor (ajuste Fluidez).
- El modo Inmersivo se llama ahora VR Nativo, y el modo 3D, Cine 3D.

<details>
<summary>Versiones anteriores</summary>

**0.3.2**
- Texturas HD: se pueden usar los packs del emulador Flycast, en JPG o PNG.
- El juego deja un registro, `log.txt`.
- Arreglado: en "¿Salir de Soulcalibur?" el stick no llegaba al botón Salir.

**0.3.1**
- Mandos VR: ataques, patada y bloqueo en la mano derecha, con el grip.
- Los botones de los mandos VR se pueden cambiar desde el visor, en Controles.
- Arreglado en el modo Inmersivo: en la pausa, Options se veía con los textos del menú de debajo
  encima, y la lista de golpes mostraba una fila de más.

**0.3.0**
- Modo VR Inmersivo: dentro del escenario, a tamaño real, en lugar de delante de una pantalla.

**0.2.0**
- Realidad virtual con OpenXR: pantalla virtual, 3D estereoscópico y mandos del visor.
- Menú del juego dentro del visor, con pestaña VR.
- Vibración en los mandos del visor y al dar golpes; pulsos más largos y fuertes.
- Arreglado: a veces el menú no aparecía al abrirlo hasta pulsar otra tecla.

</details>

## Compilar (Windows x64)

Hace falta Visual Studio 2022 con C++, LLVM (clang-cl), CMake, Ninja, el SDK de Vulkan y Python 3.

```powershell
git clone --recurse-submodules https://github.com/lokus77/SoulCaliVR.git
cd SoulCaliVR
python dreamcomp/tools/dc.py deps      # descarga SDL3 y el cargador de OpenXR
python dreamcomp/tools/dc.py setup . --disc "D:\discos\Soulcalibur (Europe) (En,Fr,De,Es).cue"
python dreamcomp/tools/dc.py build .
```

Para compilar, usa el disco en `.cue` o `.gdi`; con `.chd` hace falta además `chdman` (de MAME).
Para jugar sirven los tres.

El resultado es `build\game\SoulCaliVR.exe`. `setup` saca de tu disco el ejecutable que se traduce;
ni eso ni el código generado se suben nunca al repositorio.

| Carpeta | Qué es |
|---|---|
| `game/`, `src/` | esta versión: configuración medida del disco europeo, cámara, mandos y vibración |
| `dreamcomp/` | el motor, con el modo VR añadido; cambios en [engine-changes.md](dreamcomp/docs/engine-changes.md) |

## Créditos

- [dreamcomp](https://github.com/danielgomesvieira2000/dreamcomp) y
  [soulcalibur-recomp](https://github.com/danielgomesvieira2000/soulcalibur-recomp), de Daniel Gomes
  Vieira, de donde sale esta versión y su icono.
- [dream-recomp](https://github.com/phobos665/dream-recomp), de phobos665, que usa partes de
  [Flycast](https://github.com/flyinghead/flycast).
- Otros componentes: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
- Desarrollado con ayuda de Claude Code (Anthropic).

Soulcalibur © 1998, 1999 Namco Ltd. Proyecto de aficionados, sin relación con Bandai Namco ni Sega.

## Licencia

GPL-2.0 ([LICENSE](LICENSE)).
