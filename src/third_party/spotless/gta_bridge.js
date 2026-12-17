/* GTA6-FM bridge, injected into Spotify's PS5 frontend by the bundled Spotless.
 * Phase 1: connectivity probe + now-playing reporting. All best-effort; every
 * path is wrapped so it can never throw into Spotify's own code.
 * Talks to the GTA6-FM payload's local HTTP server on 127.0.0.1:1853. */
(function gtaBridge(){
  "use strict";
  if (window.__gtaBridge) { return; }
  window.__gtaBridge = true;
  var BASE = "http://127.0.0.1:1853/gta/";

  function nowPlaying(){
    var t = "", a = "", paused = 0;
    try {
      // document.title on the web player is usually "Song • Artist" (or "Spotify").
      var dt = document.title || "";
      if (dt && dt.indexOf("Spotify") !== 0) {
        var parts = dt.split(" • ");
        t = parts[0] || "";
        a = parts[1] || "";
      }
    } catch (e) {}
    try {
      // Anything the host app later parks here wins over the title heuristic.
      if (window.__gtaNowPlaying) {
        var m = window.__gtaNowPlaying;
        if (m.title) { t = m.title; }
        if (m.artist) { a = m.artist; }
        if (typeof m.paused !== "undefined") { paused = m.paused ? 1 : 0; }
      }
    } catch (e) {}
    return { title: t, artist: a, paused: paused };
  }

  function handleCommand(cmd){
    // Player control is added in phase 2 once connectivity is confirmed.
    if (!cmd) { return; }
  }

  function poll(){
    var m = nowPlaying();
    var q = "poll?t=" + Date.now()
          + "&title=" + encodeURIComponent(m.title)
          + "&artist=" + encodeURIComponent(m.artist)
          + "&paused=" + m.paused;
    try {
      fetch(BASE + q, { cache: "no-store" })
        .then(function(r){ return r.text(); })
        .then(function(body){ handleCommand((body || "").trim()); })
        .catch(function(){
          // fetch blocked/failed: fall back to an image beacon so the server
          // still records that the webview is alive (different CSP directive).
          try { new Image().src = BASE + "hello?via=beacon&t=" + Date.now(); } catch (e) {}
        });
    } catch (e) {}
  }

  // One-time connectivity probe over both channels, to diagnose CSP:
  try { fetch(BASE + "hello?via=fetch&t=" + Date.now(), { mode: "no-cors", cache: "no-store" }).catch(function(){}); } catch (e) {}
  try { new Image().src = BASE + "hello?via=img&t=" + Date.now(); } catch (e) {}

  try { setInterval(poll, 1500); } catch (e) {}
})();
