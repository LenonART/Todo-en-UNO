# Spotify en GTA6-FM (PS5, sin PC)

> **Todo en uno (`gta6fm-todo-en-uno.elf`)**: ya no trae la emisora Spotify. La radio es **Miami YTRadio** (YouTube Music) y Spotify se usa desde su app nativa con Spotless. Esta guía sirve para `gta6fm.elf` solo, o para el todo en uno con `ytradio=0` en `radio.txt` (radio propia sin emisora Spotify).


GTA6-FM habla directamente con Spotify desde la PS5, por HTTPS con certificado verificado (BearSSL integrado en el ELF, con los certificados raíz incluidos). **No necesitas tener el PC encendido.** `spotify_bridge.py` ya no se usa.

El audio lo reproduce la **app oficial de Spotify de la PS5** (Spotify Connect). GTA6-FM no descarga ni graba canciones: solo envía reproducir, pausa, siguiente, anterior y volumen, y lee qué canción suena para mostrarla en la rueda.

## Dos modos

| | Sin Premium (gratis, con anuncios) | Con Premium |
|---|---|---|
| Configuración | Ninguna | Client ID + iniciar sesión (pasos 1–3) |
| Al poner la emisora SPOTIFY | Se calla la radio del juego y GTA6-FM; suena la app de Spotify de la PS5 | Igual, y además Spotify empieza a sonar solo |
| Reproducir / pausa / siguiente | Botón PS → tarjeta **Música** | Automático; en la rueda, Izquierda + Cuadrado pausa/reanuda |
| Pausa al bajar del coche o cambiar de emisora | No (hazlo desde la tarjeta Música) | Sí, automática |
| Canción en la rueda | Solo `SPOTIFY` | `SPOTIFY: canción - artista` |

Spotify solo permite usar su API (control y canción actual) si la cuenta dueña de la app tiene **Premium**. Sin Premium, GTA6-FM pasa solo al modo manual. Si más adelante activas Premium, cambia solo al modo automático (Spotify puede tardar unas horas en aceptarlo).

### Spotify sin PSN (consola liberada): Spotless incluido

`gta6fm.elf` lleva dentro [Spotless](https://github.com/abhi245y/spotless) (GPL-3.0, código sin modificar en `src/third_party/spotless`). Parchea la app oficial de Spotify para iniciar sesión **sin vincular PSN**. No toca anuncios ni Premium. Se ejecuta como proceso aparte y se cierra solo al terminar.

Requisitos: Spotify **01.017.000 (PPSA05688)** instalado (el PKG lo consigues tú; ver `README.upstream.md`) y firmware 12.00 o superior. La comunidad lo reporta funcionando en 13.60.

1. Envía `gta6fm.elf`. Sale *"Spotless: Ready. Open Spotify and leave its login page open."*
2. Abre Spotify y déjalo en la pantalla de login hasta ver *"UI patch installed"* (puede tardar hasta 10 min).
3. Cierra Spotify del todo, ábrelo e inicia sesión con el código de pantalla o desde el móvil.

Se hace una vez. Con `spotless=auto` (por defecto, en `radio.txt`) GTA6-FM no lo vuelve a lanzar tras el primer parche correcto. Si Spotify se actualiza y pierde el parche, envía el comando UDP `spotless` o pon `spotless=1`. Para no usarlo: `spotless=0`. Copias de seguridad y log en `/data/spotless/`; para deshacerlo usa `Spotless-Restore.elf` del proyecto original.

### Uso sin Premium

1. Abre la app **Spotify** en la PS5 y pon música (cuenta gratuita, con anuncios).
2. Vuelve a GTA VI (deja Spotify abierto en segundo plano).
3. En el coche elige la emisora **Custom** y ve a **SPOTIFY** (primera de la lista, o mantén **Izquierda** + **Cuadrado** en la rueda).
4. Controla la música con el **botón PS → Música**.

## 1. (Solo Premium) Crear la app de Spotify

1. Entra en <https://developer.spotify.com/dashboard> e inicia sesión.
2. Crea una app y marca **Web API**.
3. En **Redirect URIs** añade exactamente:

   `http://127.0.0.1:1853/callback`

4. Copia el **Client ID**. El Client Secret no hace falta: se usa PKCE.

## 2. Configurar la PS5

Al arrancar, GTA6-FM crea o completa `/data/gta6-fm/spotify.txt`. Edítalo por FTP:

```ini
client_id=PEGA_AQUI_TU_CLIENT_ID
# Opcional: parte del nombre del dispositivo en Spotify Connect.
# Vacío = busca "PS5" / "PlayStation" / tipo consola automáticamente.
device_name=
```

Las líneas antiguas `bridge_ip`, `bridge_port` y `bridge_key` se pueden borrar; ya no se leen.

## 3. Iniciar sesión (una sola vez)

Elige una de estas dos formas:

- **En la PS5:** sintoniza la emisora **SPOTIFY** y, con la rueda abierta, pulsa **Cuadrado**. Se abre el navegador de la PS5 con el login de Spotify. Al aceptar, verás "Cuenta de Spotify conectada". Vuelve al juego.
- **Desde el móvil** (en la misma Wi-Fi): abre `http://<IP-de-la-PS5>:1853` (la notificación de la PS5 te muestra la IP) y pulsa **Conectar Spotify**. Al final, Spotify te lleva a una página `127.0.0.1` que no carga. Es normal: copia la dirección completa de esa página, vuelve a `http://<IP-de-la-PS5>:1853` y pégala en el cuadro.

La sesión se guarda en `/data/gta6-fm/spotify_token.txt` y se renueva sola. No compartas ese archivo.

## 4. Usarlo en el juego

1. Abre la app de Spotify en la PS5 y reproduce algo una vez, para que la consola aparezca en Spotify Connect.
2. Entra en GTA VI y sube a un vehículo.
3. Elige la emisora **Custom** en la rueda. **SPOTIFY** es la primera entrada de su lista.

| Control en el juego | Resultado |
|---|---|
| Mantener Izquierda (rueda) + toque de R2 / L2 | Siguiente / anterior de la lista; SPOTIFY es la primera entrada |
| Mantener Izquierda (rueda) + Cuadrado | Salta a SPOTIFY. Si ya estás en ella: inicia sesión si falta, o pausa/reanuda |
| Salir del vehículo o cambiar de emisora | Spotify se pausa solo y vuelve al regresar |

En la rueda aparece `canción - artista`. La emisora Custom del juego queda en silencio mientras suena Spotify.

Los botones solo cuentan con la rueda abierta sobre Custom. Si no responden, mira en `radio.log` las líneas `pad (wheel open): ...`.

## 5. Comandos UDP (puerto 1855, o 9112 si está libre, para un Mod Menu)

| Comando | Resultado |
|---|---|
| `spotify station` | Sintoniza la emisora SPOTIFY |
| `spotify login` | Abre el login de Spotify en el navegador de la PS5 |
| `spotify status` | `STATE|sesión|ps5|reproduciendo|volumen|dispositivo|canción|artista|álbum` |
| `spotify play` / `pause` / `next` / `prev` | Control de reproducción |
| `spotify volume 50` | Volumen de Spotify Connect al 50 % |
| `spotify devices` | Dispositivos Connect visibles |
| `spotify on` / `off` | Modo Spotify manual (pausa o reanuda la radio local) |

```bash
echo "spotify status" | nc -u -w1 <IP_DE_LA_PS5> 1855
```

## Requisitos y límites

- Los controles de reproducción de la Web API requieren **Spotify Premium**.
- La PS5 tiene que aparecer en Spotify Connect a través de la Web API. Si no aparece (`Spotify: abre la app en la PS5`), abre Spotify en la consola y reproduce algo. Spotify advierte de que algunos dispositivos no se exponen en la API; en ese caso no se puede controlar.
- La página de login escucha en el puerto `1853` de la PS5, solo en tu red local. No abras ese puerto en el router.
- Abrir el navegador de la PS5 con Cuadrado en la rueda usa `sceSystemServiceLaunchWebBrowser`; si en tu firmware no se abre, usa el método del móvil.

## Todo en uno: GTA6-FM + ps5debug-NG + generador de cuadros + Leonida

`make todo` crea `gta6fm-todo-en-uno.elf`, que lleva dentro los ELF de `extra/`:
`ps5debug.elf` (1.3.3), `framegen.elf` y `leonida.elf` (0.7). Los lanza en ese orden.

1. Con GTA VI **cerrado**, envía solo ese ELF (no envíes además los otros).
2. Espera los avisos y abre GTA VI. El menú Leonida (R3 + Derecha en la cruceta) entra solo en el modo historia.
   Con ps5debug activo, el generador espera unos segundos más después de entrar al mundo.
3. Repite los pasos cada vez que vuelvas a abrir el juego: el generador se prepara para un solo arranque.

En `/data/gta6-fm/radio.txt`, `ps5debug=0`, `framegen=0` o `leonida=0` dejan de lanzar cada uno.
Leonida necesita ps5debug. Si ps5debug ya está en marcha, no se lanza otra vez.

### Solo Leonida aplica parches

Con `leonida=1`, GTA6-FM crea `/data/gta6-fm/leonida-patches` y el generador incluido deja de aplicar sus
parches del juego, sus XML y sus perfiles de resolución. Solo conserva lo que necesita para funcionar
(`gpumem`, `fx-lifetime` y, en PS5 Pro, los de PSSR). Con `leonida=0` vuelve a aplicar los suyos.
`extra/framegen.elf` es framegen-next con el cambio de `extra/framegen-menu.patch`.

En "VI-Patches" de Leonida:
- Activa **Close game fix** (antes lo ponía el generador).
- No actives **Weather fix** (ninguna variante): con el generador cuelga el juego.
- Evita los de FPS y resolución (40 FPS, 60 FPS, 1080p, 720p): chocan con el ajuste del generador.
- Ultrawide, No clothing y Mandy/Vicky no caben junto al generador: Leonida los rechaza sin escribir nada.
- No actives la opción **120 Hz** de Leonida 0.7 junto al generador: los dos cambian el ritmo de cuadros.

Leonida 0.7 escribe sus nuevos ganchos (andar bajo el agua, humo de ruedas, radio…) justo donde antes estaban
el código de GTA6-FM y el cargador del generador. Con `leonida=1` los dos se mueven: el cargador del generador
va a `0x8F69300` y GTA6-FM a `0x8F6B400` (código) y `0xE7C7800` (datos), fuera de las zonas de Leonida.

Si activas su emisora AirPlay o Leonida Player, el nombre de la emisora de GTA6-FM puede salir cambiado.
