<h1 align="center">Todo en UNO</h1>

<p align="center">
  <b>YouTube Music en la rueda de radio de GTA VI (PS5 con jailbreak), en un solo ELF junto con ps5debug-NG, el generador de cuadros, Leonida Menu y Spotless</b><br>
  <i>Creado por <a href="https://github.com/LenonART">LenonART</a>, sobre el trabajo de los autores que aparecen en <a href="#créditos">Créditos</a></i>
</p>

---

## Qué es

**Todo en UNO** reúne en un solo payload todo lo que uso con GTA VI (PPSA38500 v01.002.001):

- **Miami YTRadio**: la radio. Pone YouTube Music en la rueda de radio del juego.
- **Spotless**: deja iniciar sesión en la app nativa de Spotify de la PS5 sin PSN. Spotify suena desde su propia app, no desde la rueda (su audio no se puede pasar a la radio y la emisora solo serviría con Premium).
- **ps5debug-NG**, **Frame Gen global ligero16** (generador de cuadros LSFG) y **Leonida Menu**, lanzados en orden: ps5debug → generador → Leonida → YTRadio.
- **Sin choques de memoria**: cada parte usa su propia zona del juego, y cuando Leonida está activo solo Leonida aplica parches del juego.

Nada modifica los archivos del juego: todo vive en memoria y desaparece al reiniciar.

## Qué hay en este repositorio

| Ruta | Contenido |
|---|---|
| `src/` | Código del lanzador (basado en GTA6-FM): orden de arranque, Spotless, distribución de memoria y la radio propia opcional |
| `extra/framegen-global.patch` | Cambio al generador global para que en GTA VI no use la memoria de Leonida y YTRadio |
| `spotify_bridge.py` | Puente opcional en el PC para la emisora Spotify (solo en `gta6fm.elf`, el build sin todo en uno) |
| `SPOTIFY_SETUP_ES.md` | Guía de la emisora Spotify de `gta6fm.elf`, el todo en uno y Leonida |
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
| `extra/ps5debug.elf` | [ps5debug-NG](https://github.com/Pharaoh2k/ps5debug-NG/releases) 1.3.3 (variante offline) |
| `extra/framegen.elf` | `ps5-fg-global` (ligero16) de [ps5-mvfg-next](https://github.com/LenonART/ps5-mvfg-next), compilado con `extra/framegen-global.patch` |
| `extra/leonida.elf` | Leonida Menu v0.7 (`LeonidaLoader_v0.7.elf`) |
| `extra/ytradio.elf` | [Miami YTRadio](https://github.com/tepaseointenso/miami-ytradio/releases) v2.0 (`miami-ytradio.elf`) |

## Uso rápido

1. Con GTA VI **cerrado**, envía solo `gta6fm-todo-en-uno.elf` al cargador de ELF.
2. Espera los avisos y abre GTA VI.
3. Leonida se abre con **R3 + Derecha**. En la rueda de radio aparece la emisora de **Miami YTRadio**. Todos los botones: [Controles del mando](#controles-del-mando).

Ajustes, botones y avisos sobre Leonida (Weather fix, 120 Hz, FPS): [SPOTIFY_SETUP_ES.md](SPOTIFY_SETUP_ES.md).

## Controles del mando

### Activar cada parte

| Parte | Cómo se activa |
|---|---|
| Todo (ps5debug-NG → generador → Leonida → Miami YTRadio, y Spotless) | Con GTA VI **cerrado**, envía `gta6fm-todo-en-uno.elf` y espera los avisos; luego abre el juego |
| Cada parte por separado | En `/data/gta6-fm/radio.txt`: `ps5debug=0`, `framegen=0`, `leonida=0` o `ytradio=0` deja de lanzarla. Con `ytradio=0` vuelve la radio propia de GTA6-FM (música local y radios por internet, sin emisora Spotify) |
| Spotify | Spotless lo prepara solo al enviar el ELF. Luego abre la app de Spotify de la PS5 y entra. `spotless=0` en `radio.txt` lo desactiva |
| Elegir música de YouTube Music | Desde el móvil: `http://IP-de-la-PS5:9201` |

### Radio: Miami YTRadio (YouTube Music)

Con la rueda de radio abierta sobre la emisora de Miami YTRadio:

| Combinación | Qué hace |
|---|---|
| Mantener **Izquierda** (cruceta) | Abre la rueda de radio del juego |
| Toque de **R2** / **L2** | Canción siguiente / anterior (o episodio, en podcasts) |
| Mantener **R2** / **L2** | Cambia de emisora o de lista de reproducción |
| Móvil: `http://IP-de-la-PS5:9201` | Buscar, elegir listas y controlar la música |

Más detalles en el [README de Miami YTRadio](https://github.com/tepaseointenso/miami-ytradio).

### Generador de cuadros (Frame Gen global ligero16)

| Combinación | Qué hace |
|---|---|
| Mantener **L1 + R1** y pulsar el **panel táctil** | Abre o cierra el menú del generador |

### Leonida Menu v0.7

| Combinación | Qué hace |
|---|---|
| **R3 + Derecha** (cruceta) | Abre el menú Leonida (solo en modo historia; se puede cambiar en el menú) |
| **L2 + R2 + Triángulo** | Abre VI2GETHER (experimental) |

Las demás funciones de Leonida muestran su botón dentro del menú.
Algunas usan botones que también usas al conducir o disparar (por ejemplo L3 en Nitro o Salto, R3 en Armas del coche, L2 + X en Parada instantánea).
Actívalas solo si las vas a usar.

### ps5debug-NG

No tiene combinaciones: corre en segundo plano (puerto 744) porque Leonida lo necesita.

## Créditos

Todo en UNO es de **LenonART**: el lanzador todo en uno con YouTube Music como radio, la emisora Spotify de `gta6fm.elf`, el puente, la distribución de memoria compartida y el cambio al generador. Cada pieza que incluye o en la que se apoya es de su autor:

| Proyecto | Autor | Qué aporta | Licencia |
|---|---|---|---|
| GTA6-FM | Autor original de GTA6-FM | Proyecto base: radio por internet y música local en la rueda | Ver [README original](docs/README_GTA6-FM_original.md) |
| [VI-Patch](https://github.com/ZiZc3/VI-Patch) | **ZiZc3** | Ingeniería inversa de la radio de GTA VI: inyección en la rueda, cuevas de código, detección de vehículo, captura del nombre | Ver su repositorio |
| [Miami YTRadio](https://github.com/tepaseointenso/miami-ytradio) | **tepaseointenso** | La radio: YouTube Music en la rueda (incluido sin cambios, `extra/ytradio.elf`) | GPL-3.0 |
| [Spotless](https://github.com/abhi245y/spotless) | **abhi245y** | Inicio de sesión de la app de Spotify sin PSN (incluido sin cambios en `src/third_party/spotless`) | GPL-3.0 |
| [ps5debug-NG](https://github.com/Pharaoh2k/ps5debug-NG) | **Pharaoh2k** (basado en ps5debug de **Ctn**) | Depurador que necesita Leonida | GPL-3.0 |
| [ps5-mvfg](https://github.com/Swordpdf/ps5-mvfg) | **Sword** ([@Swordpdf](https://github.com/Swordpdf)) y colaboradores | Generador de cuadros original | GPL-3.0 |
| [ps5-mvfg-next](https://github.com/LenonART/ps5-mvfg-next) | **LenonART** | Fork del generador y su versión global ligera | GPL-3.0 |
| [lsfg-vk](https://github.com/PancakeTAS/lsfg-vk) | **PancakeTAS** y colaboradores | Motor LSFG que usa el generador | GPL-3.0 |
| Driver Vulkan para PS5 | **Mihawk-99** | Driver Vulkan (derivado de Mesa) del generador | GPL-3.0 |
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
