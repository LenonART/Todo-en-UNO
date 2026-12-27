# Textos para publicar

---

## YouTube: descripción

**TODO EN UNO para GTA VI en PS5: YouTube Music en la radio, generador de cuadros, Leonida Menu y Spotify en un solo ELF**

Un solo payload para GTA VI (PPSA38500 v01.002.001) en PS5 con jailbreak. Envías un ELF y arranca todo, en orden y sin choques de memoria.

🔥 QUÉ TRAE
• Miami YTRadio: YouTube Music en la rueda de radio del juego
• Frame Gen global ligero16: nuevo generador de cuadros LSFG, más ligero
• Leonida Menu v0.7.1 en español: menú de mods del modo historia
• ps5debug-NG 1.3.3 (offline): lo necesita Leonida
• Spotless: inicia sesión en la app de Spotify de la PS5 sin PSN

🆕 CAMBIOS DE ESTA VERSIÓN
• La radio ahora es YouTube Music (Miami YTRadio), dentro del mismo ELF
• Fuera la emisora Spotify: su audio no se puede pasar a la radio y solo serviría con Premium. Spotify se usa desde su app nativa, gracias a Spotless
• Actualizado a Leonida Menu v0.7.1, con la traducción al español incluida (se instala sola)
• Se envía una sola vez: al cerrar el juego, se prepara solo para la siguiente partida (sin reenviar el ELF ni kernel panics)
• Memoria reorganizada: cada parte en su propia zona, sin choques
• Si Leonida está activo, solo Leonida aplica parches al juego
• Cada parte se puede apagar en /data/gta6-fm/radio.txt

▶️ CÓMO USARLO
1. Con GTA VI CERRADO, envía TODO-EN-UNO-V2.elf al cargador de ELF (puerto 9021)
2. Espera los avisos en pantalla
3. Abre GTA VI

🎮 CONTROLES
Radio (Miami YTRadio), con la rueda de radio abierta en su emisora:
• Mantener Izquierda (cruceta): abre la rueda de radio
• Toque de R2 / L2: canción siguiente / anterior
• Mantener R2 / L2: cambia de emisora o de lista
• Desde el móvil: http://IP-DE-TU-PS5:9201

Generador de cuadros (Frame Gen global ligero16):
• L1 + R1 + panel táctil: abre o cierra su menú

Leonida Menu v0.7.1:
• R3 + Derecha (cruceta): abre el menú (modo historia)
• L2 + R2 + Triángulo: VI2GETHER (experimental)

Spotify:
• Abre la app de Spotify de la PS5 e inicia sesión. Spotless la prepara sola al enviar el ELF

ps5debug-NG:
• No tiene botones: corre de fondo en el puerto 744

⚙️ APAGAR PARTES (/data/gta6-fm/radio.txt)
ps5debug=0 · framegen=0 · leonida=0 · ytradio=0 · spotless=0

🙏 CRÉDITOS
Todo en UNO por LenonART. Cada parte es de su autor:
• Miami YTRadio: tepaseointenso, https://github.com/tepaseointenso/miami-ytradio
• Leonida Menu: equipo de Leonida, https://goodfeelings.cc
• Frame Gen global ligero16 (generador de cuadros): LenonART, https://github.com/LenonART/ps5-mvfg-next
  (usa ps5-mvfg de Sword, lsfg-vk de PancakeTAS y el driver Vulkan de Mihawk-99)
• ps5debug-NG: Pharaoh2k (basado en ps5debug de Ctn), https://github.com/Pharaoh2k/ps5debug-NG
• Spotless: abhi245y, https://github.com/abhi245y/spotless
• VI-Patch: ZiZc3, https://github.com/ZiZc3/VI-Patch
• GTA6-FM: su autor original (proyecto base del lanzador)
• PS5 Payload SDK: John Tornblom, https://github.com/john-tornblom/ps5-payload-sdk
• BearSSL (Thomas Pornin), dr_libs (David Reid), stb_vorbis (Sean Barrett)
Gracias a toda la comunidad de jailbreak y homebrew de PS5.

⚠️ AVISO
Proyecto de aficionado, sin relación con Rockstar Games, Take-Two, Sony, Google ni Spotify. Úsalo solo en tu consola y con tu copia del juego. Todo vive en memoria: nada modifica los archivos del juego y desaparece al reiniciar.

#GTA6 #GTAVI #PS5 #PS5Jailbreak #YouTubeMusic #LeonidaMenu #FrameGen #Homebrew

---

## Facebook: publicación

🎮 TODO EN UNO para GTA VI en PS5 — nueva versión 🔥

Un solo ELF y arranca todo:
✅ YouTube Music en la radio del juego (Miami YTRadio)
✅ Generador de cuadros (Frame Gen global ligero16)
✅ Leonida Menu v0.7.1 en español
✅ ps5debug-NG
✅ Spotify nativo en la PS5 sin PSN (Spotless)

🆕 Novedades
• La radio ahora es YouTube Music
• Fuera la emisora Spotify (solo servía con Premium y su audio no llega a la radio). Spotify se usa desde su app
• Leonida actualizado a v0.7.1, ya traducido al español
• Un solo envío: si cierras el juego, no hay que volver a mandar el ELF
• Sin choques de memoria: solo Leonida aplica parches al juego

▶️ Uso: con GTA VI cerrado, envía TODO-EN-UNO-V2.elf al puerto 9021, espera los avisos y abre el juego.

🎮 Controles
📻 Radio: mantén Izquierda para abrir la rueda → R2 / L2 cambia canción (mantenidos, cambian de emisora o lista) → móvil: http://IP-DE-TU-PS5:9201
🖼️ Generador: L1 + R1 + panel táctil
🧩 Leonida: R3 + Derecha · VI2GETHER: L2 + R2 + Triángulo
🎧 Spotify: abre su app en la PS5 e inicia sesión

⚙️ ¿No quieres alguna parte? En /data/gta6-fm/radio.txt pon ps5debug=0, framegen=0, leonida=0, ytradio=0 o spotless=0

🙏 Créditos: Miami YTRadio (tepaseointenso) · Leonida Menu (equipo de Leonida, goodfeelings.cc) · Frame Gen global (LenonART) · ps5debug-NG (Pharaoh2k, basado en Ctn) · Spotless (abhi245y) · VI-Patch (ZiZc3) · GTA6-FM (autor original) · PS5 Payload SDK (John Tornblom). Todo en UNO por LenonART.

⚠️ Proyecto de aficionado, sin relación con Rockstar, Take-Two, Sony, Google ni Spotify. Úsalo en tu consola y con tu copia del juego.

#GTA6 #GTAVI #PS5 #PS5Jailbreak #YouTubeMusic #LeonidaMenu
