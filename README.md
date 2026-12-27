<p align="center"><img src="docs/img/portada.webp" alt="Todo en UNO" width="600"></p>

<h1 align="center">Todo en UNO</h1>

<p align="center">
  <b>YouTube Music en la rueda de radio de GTA VI (PS5 con jailbreak), en un solo ELF junto con ps5debug-NG, el generador de cuadros, un Mod Menu y Spotless</b><br>
  <i>Creado por <a href="https://github.com/LenonART">LenonART</a>, sobre el trabajo de los autores que aparecen en <a href="#créditos">Créditos</a></i>
</p>

---

## Soporte

Funciona en **todos los firmwares** de PS5 con jailbreak.

| Parte | GTA VI 01.002.001 | GTA VI 01.003.001 |
|---|---|---|
| ps5debug-NG | ✅ Sí | ✅ Sí |
| Frame Gen NEXT (generador de cuadros) | ✅ Sí | ✅ Sí |
| Mod Menu | ✅ Sí | ✅ Sí |
| Spotless | ✅ Sí | ✅ Sí |
| Miami YTRadio (v3) | ✅ Sí | ⚠️ No del todo soportado |

## Qué es

**Todo en UNO** reúne en un solo payload todo lo que uso con GTA VI (PPSA38500 v01.002.001 y v01.003.001):

- **Miami YTRadio**: la radio. Pone YouTube Music en la rueda de radio del juego.
- **Spotless**: deja iniciar sesión en la app nativa de Spotify de la PS5 sin PSN. Spotify suena desde su propia app, no desde la rueda (su audio no se puede pasar a la radio y la emisora solo serviría con Premium).
- **ps5debug-NG**, **Frame Gen NEXT** (generador de cuadros) y **Mod Menu**, lanzados en orden: ps5debug → generador → YTRadio, y el menú con la partida abierta.
- **Sin choques de memoria**: cada parte usa su propia zona del juego.

Nada modifica los archivos del juego: todo vive en memoria y desaparece al reiniciar.

## Novedades de la v23

- **Menú en español siempre.** El ELF de Open Leonida trae los textos en español, pero solo los ponía si existía `/data/openleonida/es.txt`. Ahora los pone sin ese archivo (1 byte, `menu/open_leonida_radio.py`). Los nombres propios de coches, efectos y emisoras siguen como en el juego.
- **Los dos menús ya no se tapan:** Open Leonida sale a la izquierda y el del generador a la derecha. Si había ajustes guardados se cambian una sola vez; luego se puede mover en sus propios ajustes. Con el menú del generador abierto, los botones solo le llegan a él.
- **Entra antes:** el generador ya no espera 25 s fijos por ps5debug, sino hasta que Miami YTRadio ha terminado (`native/one/ps5fg.c`, `nb_radio_in`); el menú espera 10 s tras el generador en vez de 30. Los registros se copian cada 10 s en vez de cada 3.
- **Avisos con los botones** de los dos menús, según lo elegido en sus ajustes.
- **Multiplicador:** la ayuda de esa fila dice ahora por qué está en X2. Se bloquea cuando la partida arrancó con MOTION (FSR3 vale desde el siguiente inicio), y X3 / X4 necesitan salida de 120 Hz: a 60 Hz solo cabe X2 (30 + 30).

## Novedades de la v22

- **El menú recibe su memoria del lanzador.** En la v21 su cargador pidió 3,2 MB al juego y no los obtuvo (`alloc: timed out`). Ahora `src/svc/menu_room.c` pide memoria directa del juego, como el generador, y se la entrega ya hecha. Si no sale, el cargador la pide por su cuenta como antes.
- `radio.log` dice cuánta memoria quedaba (líneas `menu room`). Prueba en PC: `tests/menu_room_test.c`.

## Novedades de la v21

- **Menú nuevo en las dos versiones: Open Leonida 0.4.0** (ELF de LenonART, en español), en lugar del anterior. Al cargar dice en pantalla con qué botón se abre. Su radio propia usa la música de `/data/openleonida/music`.
- **Un solo cambio en ese ELF** (6 bytes, `menu/open_leonida_radio.py`): en la 002 acepta que Miami YTRadio ya esté en el sonido del juego y se encadena encima. El lanzador espera hasta 60 s a que la radio entre primero, y no envía el menú si el sonido lo ocupa otra herramienta.
- El aviso 4/4 sale del registro del propio menú, copiado en `/data/mod menu/menu-openleonida.log`.
- El menú ya no pasa por ps5debug; `src/svc/menu_dbg.c` queda solo como fuente del anterior.
- Para compilar: `python3 -I menu/open_leonida_radio.py OpenLeonidaMenu-v0.4.0.elf extra/menu.elf`. Open Leonida es de otros autores: uso privado, no republicar.

## Novedades de la v20

- **Menú sin clips de cabecera y pie:** el juego se cerró dos veces (v11 y v19) justo al pedir memoria para el cuarto clip (3,4 MB). Quedan la cabecera y el pie normales.
- **Última mirada antes de enganchar:** si el juego dejó de responder, no se engancha nada. Edición: `menu/openleonida_v20.py`.

## Novedades de la v19

- **El menú entra con ps5debug-NG (744)**, como el original; el servidor propio (745) solo si nadie escucha ahí. Si no hay memoria se detiene sin escribir nada. Cada escritura se comprueba leyendo.
- **Resultado en pantalla:** OK o FALLO con el motivo (`menu-estado.txt`). Espera 30 s tras el generador.
- Edición del cargador: `menu/openleonida_v19.py`, después de `openleonida_prueba003.py`.

## Novedades de la v18

- **La v17 no arrancaba:** su candado usaba funciones de hilos antes de que el sistema las cargara. Ahora se activa al empezar `main`.
- **Generador nuevo:** el módulo y el payload de `framegen-todo-en-uno-PRIVADO 2.elf` / `codigo 3`, con nuestras adaptaciones (01.003.001, sin parches).

## Novedades de la v17

- **El menú no llegaba a arrancar:** dos hilos del lanzador usaban a la vez el acceso al kernel del SDK, que no tiene candado, y el registro se cortaba al abrirse el GTA. Ahora todas esas llamadas van de una en una (`src/svc/klock.c`). Probado solo en PC.

## Novedades de la v16

- **Arranque en cadena:** debug NG, Spotless, generador y mod menú, con un aviso por paso. El menú avisa si está esperando, cargando, listo o si falla, y lo anota cada 30 s en `radio.log`.

## Novedades de la v15

- **Cierre al cargar el menú:** la memoria se pedía con un hilo dormido dentro del núcleo, que perdía el resultado de su llamada. Ahora se usa un hilo que acaba de salir de una llamada al sistema (`PT_TO_SCX`), con los demás parados. Probado solo en PC.

## Novedades de la v14

- **Todos los registros en `/data/mod menu/`:** los del generador y de Spotless se copian ahí cada 3 s (los originales siguen donde estaban).
- **Radio propia de la 003 apagada:** su servicio de altavoz se inyecta en SceShellUI al abrir el juego. La v12 fue la primera en llegar ahí (sospecha de que impedía abrir el GTA, sin confirmar en consola).

## Novedades de la v12

- **El juego se cerraba en la 003:** en la consola `mdbg_copyin` fallaba en todas las escrituras y el cargador enganchaba igual. Ahora se escribe con `kernel_proc_copyin` (y se comprueba leyendo), cada página nueva la toca antes el propio juego, y si el menú no queda escrito no se engancha nada.
- **Ganchos de la 003:** si OnAcquire o PLAYER_PED_ID no tienen lo esperado, se encadena a lo que de verdad tengan y se anota en el registro.
- **Radio 003:** en el primer arranque se creaba `stations.txt` y no se leía.

## Novedades de la v11

- **El menú no entraba en la 002 (v9):** la memoria salía por encima de 2 GB y el cargador se negaba ("trampoline out of rel32 reach"). Ahora se pide en direcciones bajas.
- **Radio en 01.003.001:** como YTRadio solo conoce la 002, en la 003 suena la radio propia de GTA6-FM (música de `/data/gta6-fm` o USB y `stations.txt`), en vehículo, sin escribir en el juego. L3 + izquierda: siguiente (dirección candidata). No aparece en la rueda ni silencia la radio del juego.
- **Registros** del lanzador, cargador e informe en `/data/mod menu/`.

## v10, prueba para 01.003.001 (`TODO-EN-UNO-V23-PRIVADO.elf`)

Como la v9, con 72 direcciones **candidatas** (emparejadas entre las dos versiones, sin probar en consola) encendidas en la 003 por grupos; el grupo `dudosas` va apagado. Informe: `/data/mod menu/informe003.txt`. Interruptores: `/data/mod menu/funciones003.txt`; si el juego se cierra hasta 30 s después de usar una nueva, su grupo se apaga solo para la siguiente vez. En la 002 es igual que la v9. Fuente: `menu/candidatas.py` y `menu/openleonida_prueba003.py` (tras `openleonida_sin_vipatch.py`).

## Novedades de la v9 (privada)

- **Menú:** OpenLeonida dual (el tuyo) para 01.002.001 y 01.003.001. Se abre con **L3 + Cuadrado**. Sin los ports de VI-Patch: sin "No clothing" (ni su combo) y sin "Lens & screen"; el cargador ya no abre páginas de código para ellos. En la 003 faltan las funciones que tu `LEEME_DOBLE.md` lista como apagadas. Sustituye también a OpenLeonidaMenu 0.4.0, así que en la 003 ya no hay radio dentro del juego.
- **Memoria del menú:** la pide el propio juego desde su lectura del mando (`src/svc/pad_call.S`), sin parar ningún hilo. Las formas anteriores quedan de reserva.
- **Un solo aviso** en pantalla al cargar. `menu/callar.py` silencia los avisos del generador y de la radio; los registros siguen. El menú solo avisa si falla.
- **ps5debug-NG** ya no se lanza (`ps5debug_extra=1` en `radio.txt` para lanzarlo).

## Novedades de la v8 (privada)

- **Sin parches.** El generador de este ELF se compila con `TEST_DEFS=-DTODO_SIN_PARCHES=1`: no lee ni aplica el paquete de parches, VI-Patch, ficheros de parches, ni los parches de fotogramas (60 FPS, 40, 120 Hz), aunque queden activados en la consola. Las filas del menú del generador pueden seguir ahí, sin efecto. Siguen los ajustes propios del generador (memoria de GPU, motion blur, viñeta, etc.).
- **Memoria del menú:** se miran todos los hilos del juego, hay una segunda forma de pedirla sin pila, se reintenta hasta tres veces y el menú espera a que el generador termine.

## Novedades de la v7 (privada)

- **01.003.001 ya tiene menú y radio: Open Leonida 0.4.0**, incluido byte por byte. Sustituye a la página TRAINER que la v5 encendía. El lanzador lo envía cuando el generador termina (`ps5-fg: done` en su registro). Su radio pone tu música desde `/data/openleonida/music` (no YouTube Music). En 01.002.001 siguen tu Mod Menu y Miami YTRadio.
- Open Leonida es de otros autores y no trae licencia a la vista: es solo para uso privado, no republiques este ELF.
- Pon `extra/openleonida.elf` para compilar.

## Novedades de la v6 (privada)

- **El Mod Menu ya no entra a través de ps5debug.** En firmware 13.60 sus peticiones de memoria volvían vacías (`alloc failed` en `/data/mod_menu.log`) y el juego se cerraba. Ahora las atiende el propio lanzador (`src/svc/menu_dbg.c`, puerto local 745) y el cargador del menú cambia un byte para hablar con él. Cada paso queda en `/data/gta6-fm/radio.log` (líneas `menu-dbg`). Probado en PC con el código del cargador (`tests/menu_dbg_sim/`); sin probar en consola.

## Novedades de la v5 (privada)

| Parte | GTA VI 01.002.001 (PPSA38500) | GTA VI 01.003.001 | Otras versiones y otros juegos |
|---|---|---|---|
| Frame Gen NEXT | FSR 4, FSR3, MOTION y LSFG | FSR 4, FSR3, MOTION y LSFG | Flujo óptico x2 / x3 / x4 |
| Mod Menu (v0.2 editado) | Sí | Sus funciones conocidas, en la página TRAINER del generador | No |
| Miami YTRadio 2.1 | Sí | No: solo acepta 01.002.001 | No |

- **01.003.001: el menú va dentro del generador.** El Mod Menu no puede dibujarse ahí: de sus direcciones solo se conocen
  46, y ninguna es de su dibujo. Esas son las que usa la página TRAINER de Frame Gen NEXT, que sí tiene dibujo propio.
  El lanzador la pide y el generador la activa una vez (`native/one/trainer.inc`). Antes de usar cada función comprueba
  que está en su sitio en el juego; la que no aparece queda en gris. Se abre con **L1 + R1 + panel táctil** y luego
  **Triángulo**. Si la apagas en Estado, se queda apagada.
- **Mod Menu de LenonART** en lugar de Leonida 0.7.1, que ya no va dentro. VI-Patches y 120 Hz se fueron con él.
- **Sin modo 60 FPS.** Quitado, no apagado: ni la fila, ni el código del menú, ni los cuatro cambios que su cargador hacía
  en el juego aunque la opción estuviera apagada (`menu/quitar_rendimiento.py`).
- **Entra solo.** El lanzador espera a que la partida esté abierta y a que el generador termine de cargar, y lo envía una vez
  por partida. Puede tardar un par de minutos.
- **Comprueba la versión.** El cargador del menú escribe sin mirar qué versión es. Ahora el lanzador lee antes dos valores del
  juego: si no son los de 01.002.001, no envía el menú y avisa.
- **Privado:** lleva dentro `Lossless.dll` (app de pago) y un menú cuyo original es de AlexZero. No publiques este ELF.

## Qué hay en este repositorio

| Ruta | Contenido |
|---|---|
| `src/` | Código del lanzador (basado en GTA6-FM): orden de arranque, Spotless, distribución de memoria y la radio propia opcional |
| `spotify_bridge.py` | Puente opcional en el PC para la emisora Spotify (solo en `gta6fm.elf`, el build sin todo en uno) |
| `SPOTIFY_SETUP_ES.md` | Guía de la emisora Spotify de `gta6fm.elf`, y el todo en uno |
| `docs/README_GTA6-FM_original.md` | README del proyecto GTA6-FM en el que se basa |

Los ELF de otros autores **no** se incluyen. Descárgalos de sus fuentes oficiales (ver Créditos) para compilar el todo en uno.

## Compilar

Necesitas el [PS5 Payload SDK](https://github.com/john-tornblom/ps5-payload-sdk) en `/opt/ps5-payload-sdk` (Linux o WSL).

```bash
make            # gta6fm.elf (solo la radio)
make todo       # TODO-EN-UNO-V9-PRIVADO.elf
```

Para `make todo`, pon en `extra/`:

| Archivo | De dónde sale |
|---|---|
| `extra/ps5debug.elf` | [ps5debug-NG](https://github.com/Pharaoh2k/ps5debug-NG/releases) 1.3.3 (variante offline) |
| `extra/framegen.elf` | `framegen-todos-los-juegos-by-LenonART.elf` de ps5-mvfg-next, con `native/one/neighbours.h` (y `EMBED_DLL` en la versión privada) |
| `extra/menu.elf` | En `menu/`, con `base_v0.2.elf` al lado: `python3 editar.py` y luego `python3 quitar_rendimiento.py LeonidaEditado.elf ../extra/menu.elf` |
| `extra/ytradio.elf` | [Miami YTRadio](https://github.com/tepaseointenso/miami-ytradio/releases) v2.1 (`miami-ytradio.elf`) |

## Uso rápido

1. Con GTA VI **cerrado**, envía solo `TODO-EN-UNO-V9-PRIVADO.elf` al cargador de ELF. **Una sola vez** por encendido de la PS5.
2. Espera los avisos y abre GTA VI.
   El ELF se queda abierto: cuando cierras el juego, vuelve a preparar el generador, el menú y la radio para la
   siguiente partida. No hace falta enviarlo otra vez; si lo envías, avisa de que ya está abierto y no lanza nada.
3. Abre la partida y sigue jugando: el Mod Menu avisa al cargar y se abre con **R3 + Derecha**. En la rueda de radio aparece la emisora de **Miami YTRadio**. Todos los botones: [Controles del mando](#controles-del-mando).

Más ajustes: [SPOTIFY_SETUP_ES.md](SPOTIFY_SETUP_ES.md).

## Controles del mando

### Activar cada parte

| Parte | Cómo se activa |
|---|---|
| Todo (ps5debug-NG → generador → Miami YTRadio → Mod Menu, y Spotless) | Con GTA VI **cerrado**, envía `TODO-EN-UNO-V9-PRIVADO.elf` y espera los avisos; luego abre el juego |
| Cada parte por separado | En `/data/gta6-fm/radio.txt`: `ps5debug=0`, `framegen=0`, `menu=0` o `ytradio=0` deja de lanzarla. Con `ytradio=0` vuelve la radio propia de GTA6-FM (música local y radios por internet, sin emisora Spotify) |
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

### Generador de cuadros (Frame Gen NEXT)

| Combinación | Qué hace |
|---|---|
| Mantener **L1 + R1** y pulsar el **panel táctil** | Abre o cierra el menú del generador |

### Mod Menu

| Combinación | Qué hace |
|---|---|
| **R3 + Derecha** (cruceta) | Abre el menú (solo en modo historia; se cambia en `menu/opciones.json`, `abrir`) |

### ps5debug-NG

No tiene combinaciones: corre en segundo plano (puerto 744) porque el Mod Menu lo necesita.

## Créditos

Todo en UNO es de **LenonART**: el lanzador todo en uno con YouTube Music como radio, la emisora Spotify de `gta6fm.elf`, el puente, la distribución de memoria compartida y el generador de cuadros (Frame Gen global ligero16 y Frame Gen NEXT). Cada pieza que incluye o en la que se apoya es de su autor:

| Proyecto | Autor | Qué aporta | Licencia |
|---|---|---|---|
| GTA6-FM | Autor original de GTA6-FM | Proyecto base: radio por internet y música local en la rueda | Ver [README original](docs/README_GTA6-FM_original.md) |
| [VI-Patch](https://github.com/ZiZc3/VI-Patch) | **ZiZc3** | Ingeniería inversa de la radio de GTA VI: inyección en la rueda, cuevas de código, detección de vehículo, captura del nombre | Ver su repositorio |
| [Miami YTRadio](https://github.com/tepaseointenso/miami-ytradio) | **tepaseointenso** | La radio: YouTube Music en la rueda (incluido sin cambios, `extra/ytradio.elf`) | GPL-3.0 |
| [Spotless](https://github.com/abhi245y/spotless) | **abhi245y** | Inicio de sesión de la app de Spotify sin PSN (incluido sin cambios en `src/third_party/spotless`) | GPL-3.0 |
| [ps5debug-NG](https://github.com/Pharaoh2k/ps5debug-NG) | **Pharaoh2k** (basado en ps5debug de **Ctn**) | Depurador que necesita el Mod Menu | GPL-3.0 |
| [Frame Gen global / Frame Gen NEXT](https://github.com/LenonART/ps5-mvfg-next) | **LenonART** | El generador de cuadros (`extra/framegen.elf`). Se apoya en [ps5-mvfg](https://github.com/Swordpdf/ps5-mvfg) (Sword), [lsfg-vk](https://github.com/PancakeTAS/lsfg-vk) (PancakeTAS) y el driver Vulkan de Mihawk-99, todos GPL-3.0 | GPL-3.0 |
| Leonida v0.2 | **AlexZero** | Menú original del Mod Menu; edición, español y emotes de LenonART | Uso personal: no lo republiques sin su permiso |
| VI-Emotes | Autores de VI-Emotes | Lista de emotes | MIT |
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
