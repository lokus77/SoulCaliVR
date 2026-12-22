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
too: Ajustes > General > Idioma, and `language = "English"` in `soulcalibur_eu.toml`.*

**Descarga:** [Releases](../../releases). Descomprime y abre `SoulCaliVR.exe`; todo está explicado en
`LEEME.txt`.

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

## Qué tiene

- **VR Nativo:** de pie junto al ring, todo a tamaño real, y puedes mirar alrededor.
- **Cine 3D:** una pantalla virtual con el combate en profundidad. También hay pantalla plana.
- Imagen a los Hz del visor (72, 80, 90 o 120); el juego sigue a 60.
- Mandos de Quest y Pico con botones configurables, vibración y el menú dentro del visor.
- Launcher y menús en castellano. El juego, en español, inglés, francés o alemán.
- Resolución interna hasta 4x, y texturas HD con los packs de Flycast.
- También se juega en el monitor, con teclado o mando.

Probado en un solo PC y con un visor por Virtual Desktop (VDXR). Limitaciones conocidas: al girar
mucho la cabeza hay zonas negras, el modo panorámico no está en esta versión, y no se ha probado
una partida completa de principio a fin. El detalle técnico está en
[dreamcomp/docs/VR.md](dreamcomp/docs/VR.md).

## Texturas HD

Pack: [Google Drive](https://drive.google.com/open?id=1ayrOLUq1gvSUHmjYZzVGlnHsRlaNnzOO). Copia sus
archivos en `textures\`, junto al exe, y actívalo en Ajustes > Mods. Los packs hechos para la versión
USA (T1401N) sirven solo en parte.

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
