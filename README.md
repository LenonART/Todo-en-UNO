<p align="center"><img src="docs/img/portada.webp" alt="Todo en UNO" width="600"></p>

<h1 align="center">Todo en UNO</h1>

<p align="center">
  <b>YouTube Music en la rueda de radio de GTA VI (PS5 con jailbreak), en un solo ELF junto con ps5debug-NG, el generador de cuadros, un Mod Menu y Spotless</b><br>
  <i>Creado por <a href="https://github.com/LenonART">LenonART</a>, sobre el trabajo de los autores que aparecen en <a href="#créditos">Créditos</a></i>
</p>

---

## Soporte

Funciona en **todos los firmwares** de PS5 con jailbreak.

> ⚠️ **No funciona con GTA VI comprado en la PlayStation Store (PSN).**

| Parte | GTA VI 01.002.001 | GTA VI 01.003.001 |
|---|---|---|
| ps5debug-NG | ✅ Sí | ✅ Sí |
| Frame Gen NEXT (generador de cuadros) | ✅ Sí | ✅ Sí |
| Mod Menu | ✅ Sí | ✅ Sí |
| Spotless | ✅ Sí | ✅ Sí |
| Miami YTRadio (v3) | ✅ Sí | ⚠️ No del todo soportado |

Idiomas de los menús: español, inglés, francés y portugués (de Brasil).

> 🛠️ **En desarrollo:** compatibilidad con **GTA VI 01.002.002** en **firmware 13.60**.

## Qué es

**Todo en UNO** reúne en un solo payload todo lo que uso con GTA VI (PPSA38500 v01.002.001 y v01.003.001):

- **Miami YTRadio**: la radio. Pone YouTube Music en la rueda de radio del juego.
- **Spotless**: deja iniciar sesión en la app nativa de Spotify de la PS5 sin PSN. Spotify suena desde su propia app, no desde la rueda (su audio no se puede pasar a la radio y la emisora solo serviría con Premium).
- **ps5debug-NG**, **Frame Gen NEXT** (generador de cuadros) y **Mod Menu**, lanzados en orden: ps5debug → generador → YTRadio, y el menú con la partida abierta.
- **Sin choques de memoria**: cada parte usa su propia zona del juego.

Nada modifica los archivos del juego: todo vive en memoria y desaparece al reiniciar.

## Novedades de la v39

- **La cabeza y los pies que desaparecían** (capturas del 29-12-2026): el fallo está en los cuadros generados. El pelo suelto no sale en la profundidad ni en el movimiento que da el juego, y un pie rápido no estaba todavía donde se le buscaba, así que se les ponía encima el fondo.
  - LSFG (`native/m3b3/mvfg.comp`, pase 9): el personaje se busca también hacia donde se mueve, y el pelo por el color.
  - FSR3 (`native/m3b3/fsr3/fi_resolve.comp`): el pelo sigue al personaje, y el pie al borde inferior de la pantalla ya no usa el movimiento del suelo.
  - Los sombreadores nuevos se ponen en el módulo ya compilado con `native/one/module_shaders.py`. No son más grandes que los de antes.
  - Medido en PC con los mismos sombreadores y una escena hecha a mano (`native/tools/replay/personaje`). Falta verlo en la consola.
  - Para apagarlo: carpeta `ps5-fg-noheadfix` (LSFG) o `ps5-fg-fsr3-shadowmove` (FSR3) en `/data/frame gen next by LenonART/`.
- La caché de sombreadores es nueva: el primer arranque con la v39 vuelve a compilar.
- El resto es la v38.

## Novedades de la v38

- **Francés y portugués en el menú del generador** (GTA VI): fila "Idioma", ahora ENGLISH, CHINESE, ESPAÑOL, FRANÇAIS y PORTUGUÊS. Cambia al momento y se guarda. Si cambias el idioma en el Mod Menu, el generador lo toma una vez al abrir el juego; después manda su propia fila.
- **"Imagen del generador" también en el menú del generador:** página Escalado, hacia el final, debajo de "Idioma", "FSR4" o "Como la v2". Los dos menús van a la par y manda el último cambio. Se aplica al abrir el juego otra vez. Ocupa el sitio de "Capturar comparación", que ya no está.
- **FSR4:** el desenfoque de movimiento del juego se apaga una vez (estaba puesto en los registros de la v37). Se puede volver a poner en el menú del generador. No está probado que sea la causa de las estelas.
- **Avisos falsos del lanzador** corregidos.
- El menú del generador para los demás juegos sigue solo en español.
- El módulo ya compilado se cambia con `native/one/module_idiomas.py`, que compara cada byte antes de tocarlo.
- Probado solo en PC.

## Novedades de la v37

- **Imagen del generador, en el Mod Menu:** Ajustes, "Imagen del generador": "FSR4" o "Como la v2". Sustituye a la línea `imagen=` de `radio.txt` de la v36, que ya no se lee. Se ve al cerrar el juego y abrirlo otra vez.
  - "Como la v2": escalador y efectos propios del juego a 1440p y LSFG (FSR3 si la consola no tiene `Lossless.dll`).
  - Se aplica una vez por cambio; después manda el menú del generador.
- Lo demás es igual que en la v36. Probado solo en PC.

## Novedades de la v36

- **Arranque con menos parones.** En los registros de los testers, los primeros 24 a 41 s con el generador dentro tenían 4 o 5 pausas, 16 a 27 s en total. Dos causas, las dos quitadas en el módulo ya compilado con `native/one/module_quickstart.py`:
  - Los 55 shaders de FSR4 y FSR3 se compilaban otra vez en cada inicio: su caché apuntaba a `/app0`, donde el juego no puede escribir. Ahora está en `/data/frame gen next by LenonART/ps5-shader-cache-v36`. **El primer inicio aún los compila; el cambio se nota desde el segundo.**
  - Un volcado de diagnóstico escribía unas 9.500 líneas en `ps5-isa-all.txt` al arrancar. Apagado.
- **El generador entra antes por debajo del 14.00.** Ya no espera 25 s fijos: 5 s después de Miami YTRadio, o 10 s en 01.003.001. Si un inicio no acaba bien, borra los shaders guardados y el siguiente espera los 25 s; con dos malos, la espera larga se queda (`native/one/quickstart.inc`).
- **PS5 Pro:** con FSR4 pedido y PSSR vivo no se generaba ningún cuadro y la imagen quedaba en PSSR al 35 %. Ahora se apaga PSSR una vez (modo TAA). Se puede volver atrás en el menú del generador.
- **Imagen como en la v2:** desde la v37 se elige en el Mod Menu.
- Probado solo en PC: `quickstart_test`, `profiles_test` y la comprobación de los bytes cambiados del módulo.

## Novedades de la v35

- **Juego 01.002.002 (primera actualización de GTA VI):** el Mod Menu decía "no soportado" solo por el número y no entraba (visto en 13.60; el generador y la radio sí entraban). Ahora, si no conoce el número, mira el código del juego: si encaja con el de 01.002.001 o 01.003.001, usa esas direcciones. Antes de escribir comprueba, como siempre, que todas las funciones que usa estén en su sitio (`base/loader/src/game.cpp`).
- **`estado.txt`:** si el menú no entra, dice el motivo y no la lista de versiones.
- Lo demás es igual que en la v34. Probado solo en PC.

## Novedades de la v34

- **01.002.001 cargada en otra dirección:** la v33 decía "versión sin soporte" (visto en 14.42, juego en `0x50780000`). La marca que buscaba es un puntero y se mueve con el juego. Ahora la versión se sabe por el punto de entrada del programa, y si no por esa marca ya corregida (`src/svc/firmware.c`).
- **Miami YTRadio en la rueda de radio** también en 01.003.001 y en juegos cargados en otra dirección. Antes ahí solo sonaba desde el menú.
  - Aparece como la emisora "Miami YTRadio" y suena al elegirla. Con la rueda abierta, R2 es la siguiente canción y L2 la anterior.
  - La pone el Mod Menu (`menu/pages/misc/youtube_station.cpp`), sin cambiar código del juego. Usa la misma emisora oculta que Miami YTRadio en 01.002.001.
  - Se quita en Varios, Radio, "YouTube Music en la rueda de radio".
  - No está el icono propio, ni aleatorio con Cuadrado, ni volumen con Triángulo. Eso sigue en la web (puerto 9201).
- **`radio.log`:** si el juego no aparece, dice cada minuto (10 veces) qué títulos ve abiertos.
- Probado solo en PC: `tests/firmware_test.c` y 500 pruebas del menú.

## Novedades de la v33

- **Francés y portugués (de Brasil) en los dos menús**, además de español e inglés.
  - **Mod Menu:** Ajustes, primera fila, "Idioma / Langue / Language". Cambia al momento. El buscador (R3) y las ayudas también van en el idioma elegido. `language` en `settings.ini`: 0 inglés, 1 español, 2 francés, 3 portugués. Textos en `base/lang/fr.json` y `pt.json`.
  - **Frame Gen:** sigue el idioma del Mod Menu desde el siguiente inicio del juego, porque lee sus textos una vez por partida. En su fila de idioma, la tercera opción pasa a ser FRANÇAIS o PORTUGUÊS en lugar de ESPAÑOL. Con el Mod Menu en inglés, esa opción es el español. Si en esa fila se eligió inglés o chino, se queda así.
- Los avisos de inicio en pantalla siguen en español.
- Lo demás es igual que en la v32. Probado solo en PC.

## Novedades de la v32

- **Un solo ELF que detecta el firmware** y elige la ruta (`src/player/route.h`). El primer aviso dice las dos cosas, y también `radio.log`.
  - **Ruta clásica, por debajo del 14.00:** el orden, las esperas y la memoria de la v22, la última vista funcionando en 13.60. El generador espera 25 s y el menú 30 s más. El menú recibe memoria directa del juego (`src/svc/menu_room.c`, de vuelta) y su cargador la usa (`given_memory.hpp`, `src/svc/menu_given.h`). Si no hay, usa la suya, como en la v31.
  - **Ruta 14.xx:** la misma de la v31.
- **`/data/mod menu/estado.txt`:** una línea por pieza. Dice cuál entró y cuál no.
- Por debajo del 14 ya no se miran los puertos 9021 y 744 cada dos segundos. La lectura de la dirección del juego va con el mismo cierre que las demás lecturas del kernel.
- **Diferencia con la v22 en la ruta clásica:** el menú es el nuevo (0.5.x, con idioma) y Miami YTRadio es el compilado de su código, con los mismos ganchos en 01.002.001.
- La causa del fallo por debajo del 14 no está confirmada. Probado solo en PC: `tests/route_test.c`, `tests/menu_room_test.c` y las pruebas de Open Leonida.

## Novedades de la v31

- **Idioma del menú:** Ajustes, primera fila, "Idioma / Language". Español o inglés, cambia al momento y queda guardado (`language` en `settings.ini`). El español viene de `base/lang/es.json`; el inglés es el texto original.
- **Buscador (R3):** desde la v28 solo encontraba filas por su nombre en inglés. Ahora busca en el idioma de la pantalla y también en inglés.
- **Avisos del menú** en el idioma elegido, sin repetirse. Traducidos 290 textos que seguían en inglés: cuerpo, piezas de vehículo y edificios.
- **Arreglos nuevos de Open Leonida 0.5.1:** atravesar paredes sin empujones ni caídas, modo incógnito y hasta 50 guardaespaldas.
- **Fuera a propósito:** los modelos y las páginas para adultos.
- Probado solo en PC: pruebas de Open Leonida (base, cargador y 495 del menú).

## Novedades de la v30

- **Generador completo con el juego en otra dirección** (FSR 4, FSR 3, MOTION y su menú entero). LenonART confirmó la v29 en la consola con 14.23: el flujo óptico entra. El módulo se compiló para la dirección habitual, pero todas sus direcciones del juego salen de una sola función. El cargador cambia esos bytes en su copia antes de entregarla (`native/one/moved.h`); el módulo no se recompila.
- **Reserva:** si el completo entra y falla, o tres inicios seguidos se cierran antes de que cargue, el siguiente inicio usa el flujo óptico. Queda anotado en `/data/frame gen next by LenonART/ps5-fg-moved-optico-v30`; al borrarlo se vuelve a intentar el completo. También se usa si el juego cae por encima de los 2 GiB.
- Probado solo en PC: `native/one/tests/run_moved_test.sh` ejecuta la función real del módulo, antes y después, con todas las direcciones de las dos versiones y siete direcciones de carga.

## Novedades de la v29

- **Juego cargado en otra dirección** (visto en una consola con 14.23 y 01.003.001, con el código legible). La dirección no dice qué copia es: decide si el código se deja leer y escribir. La v28 decía "cargado en otra dirección, no lo toco". Ahora la prueba de escritura va a la dirección real y, si sale bien, en el siguiente inicio entran las tres partes:
  - **Generador:** el módulo de GTA VI tiene escrita la dirección habitual, así que entra la parte para cualquier juego (`global/`), que busca las direcciones. Da flujo óptico x2, sin FSR 4 ni vectores de movimiento. En PS5 base libera 1 GiB de memoria de vídeo del juego, como la otra.
  - **Menú:** se envía cuando el generador ha terminado, y él espera al modo historia.
  - **Miami YTRadio:** solo por la emisora del menú, en las dos versiones del juego.
- **Código oculto:** la parte para cualquier juego ya no busca hueco ni escribe en código que no se deja leer (`code_read` en `glob_core.c`).
- Probado solo en PC. Registro del generador en ese caso: `otros-juegos-ps5-fg-global.txt`.

## Novedades de la v28

- **Menú Open Leonida 0.5.0** (MIT, James St-Pierre), compilado de su código con los textos en español. Sustituye a la 0.4.0 en las dos versiones. Trae su propia memoria, así que `menu_room.c` ya no se usa.
- **Copias compradas en 14.42.** El juego se carga en otra dirección y su código no se deja leer. El lanzador busca la dirección (`fw_game_base`) y, si el código está oculto, manda solo el menú, que usa los datos del juego y kstuff. El generador no puede entrar ahí.
- **YouTube Music en 01.003.001.** Miami YTRadio no toca esa versión del juego: envía su sonido al menú por un puerto de la propia consola (`src/menu_link.c` en su código, 127.0.0.1:9119). En el menú: Mi música, Mi música en la radio. Siguiente y anterior cambian la canción de Miami YTRadio.
- **Miami YTRadio 2.1 compilado de su código.** Con el código del juego oculto no lo mira nunca: leerlo por las tablas de páginas apaga la consola.
- Los registros de Miami YTRadio y del menú también están en `/data/mod menu/` (`ytradio.log`, `ytradio-juego.log`, `menu.log`).
- Probado solo en PC: `tests/firmware_test.c`, las pruebas de Open Leonida y 6 s de sonido entre las dos piezas sin cortes.

## Novedades de la v27

- En una consola 14.42 la v25 paso la prueba de escritura, pero al cerrar el juego ya no respondian ni el cargador de
  ELF (puerto 9021) ni ps5debug, y no se envio ninguna pieza. No se sabe aun por que. Ahora, si el 9021 no responde, el
  lanzador arranca su propia copia del cargador (ps5-payload-dev/elfldr, GPL-3.0, en `src/third_party/elfldr`). Si esa
  tampoco responde, mete la pieza directamente en un proceso nuevo (`src/svc/own_loader.c`).
- `radio.log` apunta cuando esos puertos dejan de responder, y el numero de error.
- Si `escritura-14.txt` dice `bien` para la misma copia del juego y el mismo firmware, se salta el paso 1.
  `entrada-14.txt` se queda en `dentro` si la consola se apago con las piezas puestas: entonces se repite el paso 1.
- Miami YTRadio en 14.xx va con el juego ya abierto y revisado, y solo en 01.002.001.
- Si el juego no responde, el registro dice donde esta cargado y que contesta cada lectura.
- Pruebas: `tests/own_loader_test.c`, `tests/firmware_test.c`.

## Novedades de la v26

- **Avisos claros en 14.xx.** El juego se abre dos veces: la primera solo se revisa y en la segunda entran los mods. Los avisos dicen ahora "PASO 1 de 2" y "PASO 2 de 2", y el segundo se repite cada minuto, hasta tres veces, si el juego sigue cerrado.

## Novedades de la v25

- **Prueba de escritura en 14.xx.** Una consola con 14.42 ya mostró que el código del juego se lee por mdbg aunque el mapa de memoria diga "solo ejecución". Falta saber si se deja escribir. En un inicio limpio, el lanzador lee todas las páginas del código, escribe 16 bytes en el final sin usar y los deja como estaban (`src/svc/firmware.c`, `fw_game_try`). Solo si eso va bien entran el generador, la radio y el menú en el inicio siguiente.
- **Cada paso queda en disco antes de hacerse.** Si la consola se reinicia, `/data/mod menu/` dice en qué paso fue. La prueba no se repite sola: para volver a intentarla, borra `/data/mod menu/escritura-14.txt`.
- **`PRUEBA-GENERADOR.elf`** (`make prueba2`), para otras personas con 14.xx: la prueba anterior y el generador, sin Lossless.dll, sin menú y sin radio. El generador se compila con `NODLL=1` y `-DPROC_WRITE_STEPS_ON=1` (`native/m2r/proc_write.h`), que apunta cada escritura en `pasos-14.log`.
- En 13.60 y anteriores no cambia nada.

## Novedades de la v24

- **Firmware 14.23, 14.40 y 14.42.** Antes no salía nada: el arranque del SDK termina el payload sin avisar en un firmware que no conoce, y las partes llegaban a la 14.22 (ps5debug-NG 1.3.3 y el módulo de radio de YTRadio, a la 13.60). El lanzador y Spotless se compilan con el SDK del 27-12-2026. Las partes ya compiladas se amplían con `menu/firmware_14.py`. En 13.60 y anteriores siguen eligiendo lo mismo que antes.
- **ps5debug-NG 1.3.5** (compilado de su código con clang 18.1.3) en 14.xx; en los demás firmwares sigue la 1.3.3 de siempre.
- **En 14.xx se revisa el juego antes de tocarlo.** Ese firmware puede proteger el código del juego, y leerlo o escribirlo por otra vía puede reiniciar la consola. El lanzador lee unos bytes solo por mdbg (`src/svc/firmware.c`), sin fiarse del mapa de memoria, que marca "solo ejecución" también en copias que sí se dejan leer ([ViceTuner #132](https://github.com/HSgod/ViceTuner/issues/132)). Si está abierto, pide cerrar y volver a abrir el juego, y entonces entran el generador, la radio y el menú. Si está protegido, avisa y no toca nada.
- **Firmware más nuevo que 14.42:** sale un aviso y queda en `/data/mod menu/arranque.log` (`src/svc/firmware_start.c`).
- `PRUEBA-FIRMWARE.elf` (`make prueba`): prueba pequeña que solo lee, sin otros programas dentro. Prueba en PC: `tests/firmware_test.c`.
- Compilar con el SDK actual: `PS5_PAYLOAD_SDK` con un `crt1.o` que conozca la 14.42.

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

## v10, prueba para 01.003.001 (`TODO-EN-UNO-V27-PRIVADO.elf`)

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
