<h1 align="center">Todo en UNO</h1>

<p align="center">
  <b>Radio propia y Spotify en la rueda de radio de GTA VI (PS5 con jailbreak), en un solo ELF junto con ps5debug-NG, el generador de cuadros y Leonida Menu</b><br>
  <i>Creado por <a href="https://github.com/LenonART">LenonART</a>, sobre el trabajo de los autores que aparecen en <a href="#créditos">Créditos</a></i>
</p>

---

## Qué es

**Todo en UNO** reúne en un solo payload todo lo que uso con GTA VI (PPSA38500 v01.002.001):

- **GTA6-FM con Spotify**: añade la emisora **Custom / SPOTIFY** a la rueda de radio. Reproduce radios por internet y tu música, y controla la app de Spotify de la PS5 con el mando.
- **ps5debug-NG**, **Frame Gen NEXT** (generador de cuadros) y **Leonida Menu**, lanzados en orden: ps5debug → generador → Leonida.
- **Sin choques de memoria**: cada parte usa su propia zona del juego, y cuando Leonida está activo solo Leonida aplica parches del juego.

Nada modifica los archivos del juego: todo vive en memoria y desaparece al reiniciar.

## Qué hay en este repositorio

| Ruta | Contenido |
|---|---|
| `src/` | Código de GTA6-FM con los cambios de Todo en UNO: Spotify, puente JS, distribución de memoria y lanzador |
| `extra/framegen-menu.patch` | Cambio al generador para que solo Leonida aplique parches |
| `tools/fgpatch.py` | Script que aplica ese cambio al código del generador |
| `spotify_bridge.py` | Puente opcional en el PC para Spotify |
| `SPOTIFY_SETUP_ES.md` | Guía completa: Spotify, botones, todo en uno y Leonida |
| `docs/README_GTA6-FM_original.md` | README del proyecto GTA6-FM en el que se basa |

Los ELF de otros autores **no** se incluyen. Descárgalos de sus fuentes oficiales (ver Créditos) para compilar el todo en uno.

## Compilar

Necesitas el [PS5 Payload SDK](https://github.com/john-tornblom/ps5-payload-sdk) en `/opt/ps5-payload-sdk` (Linux o WSL).

```bash
make            # gta6fm.elf (solo la radio)
make todo       # gta6fm-todo-en-uno.elf
```

Para `make todo`, pon en `extra/`:

| Archivo | De dónde sale |
|---|---|
| `extra/ps5debug.elf` | [ps5debug-NG](https://github.com/Pharaoh2k/ps5debug-NG/releases) 1.3.3 |
| `extra/framegen.elf` | [ps5-mvfg-next](https://github.com/LenonART/ps5-mvfg-next) compilado con `extra/framegen-menu.patch` |
| `extra/leonida.elf` | Leonida Menu v0.7 (`LeonidaLoader_v0.7.elf`) |

## Uso rápido

1. Con GTA VI **cerrado**, envía solo `gta6fm-todo-en-uno.elf` al cargador de ELF.
2. Espera los avisos y abre GTA VI.
3. Leonida se abre con **R3 + Derecha**. En la rueda de radio, elige **SPOTIFY / Custom**.

Ajustes, botones y avisos sobre Leonida (Weather fix, 120 Hz, FPS): [SPOTIFY_SETUP_ES.md](SPOTIFY_SETUP_ES.md).

## Créditos

Todo en UNO es de **LenonART**: Spotify en la rueda, el puente, el lanzador todo en uno, la distribución de memoria compartida y el cambio al generador. Cada pieza que incluye o en la que se apoya es de su autor:

| Proyecto | Autor | Qué aporta | Licencia |
|---|---|---|---|
| GTA6-FM | Autor original de GTA6-FM | Proyecto base: radio por internet y música local en la rueda | Ver [README original](docs/README_GTA6-FM_original.md) |
| [VI-Patch](https://github.com/ZiZc3/VI-Patch) | **ZiZc3** | Ingeniería inversa de la radio de GTA VI: inyección en la rueda, cuevas de código, detección de vehículo, captura del nombre | Ver su repositorio |
| [Spotless](https://github.com/abhi245y/spotless) | **abhi245y** | Inicio de sesión de la app de Spotify sin PSN (incluido sin cambios en `src/third_party/spotless`) | GPL-3.0 |
| [ps5debug-NG](https://github.com/Pharaoh2k/ps5debug-NG) | **Pharaoh2k** (basado en ps5debug de **Ctn**) | Depurador que necesita Leonida | GPL-3.0 |
| [ps5-mvfg](https://github.com/Swordpdf/ps5-mvfg) | **Sword** ([@Swordpdf](https://github.com/Swordpdf)) y colaboradores | Generador de cuadros original | GPL-3.0 |
| [ps5-mvfg-next](https://github.com/LenonART/ps5-mvfg-next) | **LenonART** | Fork del generador (Frame Gen NEXT) | GPL-3.0 |
| Leonida Menu | **Equipo de Leonida** ([goodfeelings.cc](https://goodfeelings.cc)) | Menú de mods del modo historia | Ver su distribución |
| [BearSSL](https://bearssl.org/) | **Thomas Pornin** | HTTPS para la Web API de Spotify | MIT |
| [dr_libs](https://github.com/mackron/dr_libs) | **David Reid** | Decodificación de MP3, FLAC y WAV | Dominio público / MIT-0 |
| [stb_vorbis](https://github.com/nothings/stb) | **Sean Barrett** | Decodificación de OGG Vorbis | Dominio público / MIT |
| [PS5 Payload SDK](https://github.com/john-tornblom/ps5-payload-sdk) | **John Tornblom** | SDK para compilar los payloads | Ver su repositorio |
| Emisoras | Ver [lista de emisoras](docs/README_GTA6-FM_original.md#station-credits) | Radios por internet gratuitas | De cada emisora |

Y gracias a toda la comunidad de jailbreak y homebrew de PS5.

## Aviso

Proyecto de aficionado, sin relación con Rockstar Games, Take-Two, Sony ni Spotify. Úsalo solo en tu propia consola y con tu propia copia del juego. No captura ni descifra el audio de Spotify: solo controla la app oficial.

## Licencia

Como incluye Spotless (GPL-3.0), este repositorio se distribuye bajo **GPL-3.0** ([LICENSE](LICENSE)). Las partes de terceros conservan su licencia original.
