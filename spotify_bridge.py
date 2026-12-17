#!/usr/bin/env python3
"""GTA6-FM Spotify Connect bridge.

Runs on a PC on the same LAN as the PS5. It performs Spotify OAuth/HTTPS
requests and exposes a small authenticated UDP command endpoint to GTA6-FM.
The PS5 never receives Spotify audio or OAuth tokens.
"""
from __future__ import annotations

import base64
import hashlib
import html
import json
import os
import secrets
import socketserver
import threading
import time
import urllib.error
import urllib.parse
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

ROOT = Path(__file__).resolve().parent
CONFIG_PATH = ROOT / "spotify_bridge.json"
HTTP_HOST = "127.0.0.1"
HTTP_PORT = 1853
UDP_HOST = "0.0.0.0"
UDP_PORT = 9120
API_ROOT = "https://api.spotify.com/v1"
AUTH_URL = "https://accounts.spotify.com/authorize"
TOKEN_URL = "https://accounts.spotify.com/api/token"
SCOPES = "user-read-playback-state user-read-currently-playing user-modify-playback-state"


def _default_config() -> dict:
    return {
        "client_id": "",
        "redirect_uri": f"http://127.0.0.1:{HTTP_PORT}/callback",
        "bridge_key": secrets.token_hex(24),
        "selected_device_id": "",
        "access_token": "",
        "refresh_token": "",
        "expires_at": 0,
    }


def load_config() -> dict:
    if not CONFIG_PATH.exists():
        cfg = _default_config()
        save_config(cfg)
        return cfg
    try:
        cfg = json.loads(CONFIG_PATH.read_text(encoding="utf-8"))
    except Exception as exc:
        raise RuntimeError(f"No se pudo leer {CONFIG_PATH.name}: {exc}") from exc
    defaults = _default_config()
    for key, value in defaults.items():
        cfg.setdefault(key, value)
    return cfg


def save_config(cfg: dict) -> None:
    tmp = CONFIG_PATH.with_suffix(".tmp")
    tmp.write_text(json.dumps(cfg, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    try:
        os.chmod(tmp, 0o600)
    except OSError:
        pass
    tmp.replace(CONFIG_PATH)
    try:
        os.chmod(CONFIG_PATH, 0o600)
    except OSError:
        pass


class SpotifyError(Exception):
    def __init__(self, code: str, message: str):
        super().__init__(message)
        self.code = code
        self.message = message


class SpotifyBridge:
    def __init__(self, cfg: dict):
        self.cfg = cfg
        self.lock = threading.RLock()
        self.devices_cache: list[dict] = []
        self.devices_cache_at = 0.0

    def authenticated(self) -> bool:
        return bool(self.cfg.get("access_token") and self.cfg.get("refresh_token"))

    def _token_request(self, data: dict) -> dict:
        body = urllib.parse.urlencode(data).encode("utf-8")
        req = urllib.request.Request(
            TOKEN_URL, data=body,
            headers={"Content-Type": "application/x-www-form-urlencoded"},
            method="POST",
        )
        try:
            with urllib.request.urlopen(req, timeout=12) as res:
                return json.loads(res.read().decode("utf-8"))
        except urllib.error.HTTPError as exc:
            detail = exc.read().decode("utf-8", "replace")[:300]
            raise SpotifyError("TOKEN_ERROR", f"Spotify token endpoint: HTTP {exc.code} {detail}") from exc
        except Exception as exc:
            raise SpotifyError("NETWORK_ERROR", f"No se pudo conectar con Spotify: {exc}") from exc

    def exchange_code(self, code: str, verifier: str) -> None:
        result = self._token_request({
            "client_id": self.cfg["client_id"],
            "grant_type": "authorization_code",
            "code": code,
            "redirect_uri": self.cfg["redirect_uri"],
            "code_verifier": verifier,
        })
        with self.lock:
            self.cfg["access_token"] = result["access_token"]
            self.cfg["refresh_token"] = result.get("refresh_token", self.cfg.get("refresh_token", ""))
            self.cfg["expires_at"] = int(time.time()) + int(result.get("expires_in", 3600))
            save_config(self.cfg)

    def _refresh_if_needed(self) -> None:
        with self.lock:
            if not self.cfg.get("refresh_token"):
                raise SpotifyError("AUTH_REQUIRED", "Primero inicia sesión desde el panel del bridge.")
            if int(self.cfg.get("expires_at", 0)) > int(time.time()) + 90:
                return
            refresh = self.cfg["refresh_token"]
        result = self._token_request({
            "client_id": self.cfg["client_id"],
            "grant_type": "refresh_token",
            "refresh_token": refresh,
        })
        with self.lock:
            self.cfg["access_token"] = result["access_token"]
            self.cfg["refresh_token"] = result.get("refresh_token", refresh)
            self.cfg["expires_at"] = int(time.time()) + int(result.get("expires_in", 3600))
            save_config(self.cfg)

    def api(self, method: str, path: str, payload: dict | None = None):
        self._refresh_if_needed()
        with self.lock:
            token = self.cfg["access_token"]
        data = None if payload is None else json.dumps(payload).encode("utf-8")
        req = urllib.request.Request(
            API_ROOT + path,
            data=data,
            headers={"Authorization": f"Bearer {token}", "Content-Type": "application/json"},
            method=method,
        )
        try:
            with urllib.request.urlopen(req, timeout=12) as res:
                raw = res.read()
                return json.loads(raw.decode("utf-8")) if raw else {}
        except urllib.error.HTTPError as exc:
            detail = exc.read().decode("utf-8", "replace")[:500]
            if exc.code == 401:
                raise SpotifyError("AUTH_EXPIRED", "La autorización de Spotify caducó. Vuelve a iniciar sesión.") from exc
            if exc.code == 403:
                raise SpotifyError("PREMIUM_OR_SCOPE", "Spotify rechazó el control. Comprueba Premium, permisos y disponibilidad del dispositivo.") from exc
            if exc.code == 404:
                raise SpotifyError("DEVICE_UNAVAILABLE", "Spotify no encuentra el dispositivo PS5 seleccionado. Abre Spotify en la consola.") from exc
            if exc.code == 429:
                raise SpotifyError("RATE_LIMIT", "Spotify limitó temporalmente las solicitudes. Espera unos segundos.") from exc
            raise SpotifyError(f"HTTP_{exc.code}", detail or f"Spotify HTTP {exc.code}") from exc
        except urllib.error.URLError as exc:
            raise SpotifyError("NETWORK_ERROR", f"Error de red con Spotify: {exc}") from exc

    def get_devices(self, force: bool = False) -> list[dict]:
        now = time.time()
        with self.lock:
            if not force and now - self.devices_cache_at < 8:
                return list(self.devices_cache)
        result = self.api("GET", "/me/player/devices")
        devices = result.get("devices", [])
        with self.lock:
            self.devices_cache = devices
            self.devices_cache_at = now
            selected = self.cfg.get("selected_device_id", "")
            if selected and not any(d.get("id") == selected for d in devices):
                self.cfg["selected_device_id"] = ""
                selected = ""
            if not selected:
                for d in devices:
                    name = (d.get("name") or "").lower()
                    if "ps5" in name or "playstation" in name:
                        self.cfg["selected_device_id"] = d.get("id") or ""
                        save_config(self.cfg)
                        break
        return devices

    def selected_device(self, force: bool = False) -> dict | None:
        devices = self.get_devices(force=force)
        with self.lock:
            selected_id = self.cfg.get("selected_device_id", "")
        if selected_id:
            for device in devices:
                if device.get("id") == selected_id:
                    return device
        return None

    def choose_device(self, device_id: str) -> None:
        devices = self.get_devices(force=True)
        device = next((d for d in devices if d.get("id") == device_id), None)
        if not device:
            raise SpotifyError("DEVICE_NOT_FOUND", "Ese dispositivo ya no aparece en Spotify Connect.")
        with self.lock:
            self.cfg["selected_device_id"] = device_id
            save_config(self.cfg)

    @staticmethod
    def _clean(value, limit: int = 72) -> str:
        text = str(value or "").replace("|", "/").replace("\r", " ").replace("\n", " ")
        return " ".join(text.split())[:limit]

    def status_line(self) -> str:
        if not self.authenticated():
            return "ERR|AUTH_REQUIRED|Abre http://127.0.0.1:1853 y autoriza Spotify"
        try:
            device = self.selected_device()
            playback = self.api("GET", "/me/player")
            current = playback.get("device") or device or {}
            # Some Spotify Connect clients are not returned by /me/player/devices,
            # but may still appear as the active device in /me/player.
            if not device and current.get("id"):
                current_name = (current.get("name") or "").lower()
                if "ps5" in current_name or "playstation" in current_name:
                    device = current
                    with self.lock:
                        self.cfg["selected_device_id"] = current["id"]
                        save_config(self.cfg)
            item = playback.get("item") or {}
            artists = item.get("artists") or []
            artist = ", ".join(a.get("name", "") for a in artists if a.get("name"))
            track = item.get("name", "")
            album = (item.get("album") or {}).get("name", "")
            found = bool(device)
            playing = bool(playback.get("is_playing", False))
            volume = current.get("volume_percent")
            if volume is None:
                volume = -1
            return "STATE|1|{}|{}|{}|{}|{}|{}|{}".format(
                1 if found else 0, 1 if playing else 0, int(volume),
                self._clean((device or {}).get("name") or current.get("name", "PS5")),
                self._clean(track), self._clean(artist), self._clean(album),
            )
        except SpotifyError as exc:
            if exc.code == "HTTP_204":
                return "STATE|1|{}|0|-1|{}|||".format(
                    1 if self.selected_device() else 0,
                    self._clean((self.selected_device() or {}).get("name", "PS5")),
                )
            return f"ERR|{exc.code}|{self._clean(exc.message, 180)}"

    def command(self, command: str) -> str:
        cmd = command.strip().lower()
        if cmd == "status":
            return self.status_line()
        if cmd == "devices":
            try:
                devices = self.get_devices(force=True)
                names = [self._clean(d.get("name", "?"), 40) for d in devices]
                return "DEVICES|" + ";".join(names[:12])
            except SpotifyError as exc:
                return f"ERR|{exc.code}|{self._clean(exc.message, 180)}"
        try:
            device = self.selected_device()
            if not device:
                # A currently active PS5 can occasionally be visible in /me/player
                # even when the available-devices list omits that model.
                playback = self.api("GET", "/me/player")
                current = playback.get("device") or {}
                name = (current.get("name") or "").lower()
                if current.get("id") and ("ps5" in name or "playstation" in name):
                    device = current
                    with self.lock:
                        self.cfg["selected_device_id"] = current["id"]
                        save_config(self.cfg)
            if not device:
                return "ERR|PS5_NOT_FOUND|Abre Spotify en PS5 y selecciónala en http://127.0.0.1:1853"
            if device.get("is_restricted"):
                return "ERR|DEVICE_RESTRICTED|Spotify no permite controlar este dispositivo"
            device_id = urllib.parse.quote(device["id"], safe="")
            if cmd == "play":
                self.api("PUT", f"/me/player/play?device_id={device_id}", {})
            elif cmd == "pause":
                self.api("PUT", f"/me/player/pause?device_id={device_id}")
            elif cmd == "next":
                self.api("POST", f"/me/player/next?device_id={device_id}")
            elif cmd in ("prev", "previous"):
                self.api("POST", f"/me/player/previous?device_id={device_id}")
            elif cmd.startswith("volume "):
                try:
                    value = max(0, min(100, int(cmd.split(None, 1)[1])))
                except (ValueError, IndexError):
                    return "ERR|BAD_VOLUME|Usa spotify volume 0-100"
                if not device.get("supports_volume", False):
                    return "ERR|VOLUME_UNSUPPORTED|Este dispositivo no permite volumen por Spotify Connect"
                self.api("PUT", f"/me/player/volume?volume_percent={value}&device_id={device_id}")
            else:
                return "ERR|UNKNOWN_COMMAND|Usa play, pause, next, prev, volume N o status"
            return "OK|" + cmd
        except SpotifyError as exc:
            return f"ERR|{exc.code}|{self._clean(exc.message, 180)}"


CFG = load_config()
BRIDGE = SpotifyBridge(CFG)
OAUTH_LOCK = threading.Lock()
OAUTH_STATE = ""
OAUTH_VERIFIER = ""


def _pkce_pair() -> tuple[str, str]:
    verifier = secrets.token_urlsafe(64)[:96]
    digest = hashlib.sha256(verifier.encode("ascii")).digest()
    challenge = base64.urlsafe_b64encode(digest).decode("ascii").rstrip("=")
    return verifier, challenge


class WebHandler(BaseHTTPRequestHandler):
    def log_message(self, fmt, *args):
        print("[web] " + fmt % args)

    def _send(self, status: int, body: str, content_type: str = "text/html; charset=utf-8"):
        raw = body.encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(raw)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(raw)

    def do_GET(self):
        global OAUTH_STATE, OAUTH_VERIFIER
        parsed = urllib.parse.urlparse(self.path)
        if parsed.path == "/login":
            if not CFG.get("client_id"):
                return self._send(400, "Configura client_id en spotify_bridge.json y reinicia el bridge.")
            verifier, challenge = _pkce_pair()
            state = secrets.token_urlsafe(24)
            with OAUTH_LOCK:
                OAUTH_STATE, OAUTH_VERIFIER = state, verifier
            params = {
                "client_id": CFG["client_id"], "response_type": "code",
                "redirect_uri": CFG["redirect_uri"], "scope": SCOPES,
                "state": state, "code_challenge_method": "S256",
                "code_challenge": challenge,
            }
            url = AUTH_URL + "?" + urllib.parse.urlencode(params)
            self.send_response(302)
            self.send_header("Location", url)
            self.end_headers()
            return
        if parsed.path == "/callback":
            query = urllib.parse.parse_qs(parsed.query)
            state = (query.get("state") or [""])[0]
            code = (query.get("code") or [""])[0]
            error = (query.get("error") or [""])[0]
            with OAUTH_LOCK:
                valid = bool(state and state == OAUTH_STATE)
                verifier = OAUTH_VERIFIER
                OAUTH_STATE = OAUTH_VERIFIER = ""
            if error:
                return self._send(400, "Spotify rechazó la autorización: " + html.escape(error))
            if not valid or not code:
                return self._send(400, "Estado OAuth no válido. Vuelve a iniciar sesión desde el panel.")
            try:
                BRIDGE.exchange_code(code, verifier)
                return self._send(200, "<h2>Spotify conectado</h2><p>Ya puedes volver a GTA6-FM.</p><a href='/'>Volver al panel</a>")
            except SpotifyError as exc:
                return self._send(502, html.escape(f"{exc.code}: {exc.message}"))
        if parsed.path == "/status":
            data = {"authenticated": BRIDGE.authenticated(), "status": BRIDGE.status_line()}
            return self._send(200, json.dumps(data, ensure_ascii=False), "application/json; charset=utf-8")
        if parsed.path == "/logout":
            with BRIDGE.lock:
                for key in ("access_token", "refresh_token", "expires_at", "selected_device_id"):
                    CFG[key] = "" if key != "expires_at" else 0
                save_config(CFG)
            return self._send(200, "<p>Sesión local desconectada.</p><a href='/'>Volver</a>")
        if parsed.path != "/":
            return self._send(404, "Not found")

        authenticated = BRIDGE.authenticated()
        devices = []
        error_text = ""
        if authenticated:
            try:
                devices = BRIDGE.get_devices(force=True)
            except SpotifyError as exc:
                error_text = f"{exc.code}: {exc.message}"
        selected = CFG.get("selected_device_id", "")
        options = "".join(
            "<option value='{id}' {sel}>{name} — {kind}{extra}</option>".format(
                id=html.escape(d.get("id", ""), quote=True),
                sel="selected" if d.get("id") == selected else "",
                name=html.escape(d.get("name", "Dispositivo")),
                kind=html.escape(d.get("type", "device")),
                extra=" (restringido)" if d.get("is_restricted") else "",
            ) for d in devices
        )
        if not options:
            options = "<option value=''>No hay dispositivos visibles</option>"
        auth_html = "<p class='ok'>Cuenta Spotify autorizada</p>" if authenticated else "<p class='warn'>Spotify aún no está conectado</p><a class='btn' href='/login'>Conectar Spotify</a>"
        device_html = "" if not authenticated else f"""
          <h2>Dispositivo de reproducción</h2>
          <p>Abre Spotify en PS5 y empieza a reproducir para que aparezca en la lista. Selecciona la consola, no el PC ni el móvil.</p>
          <form method='post' action='/select'><select name='device_id'>{options}</select><button>Guardar dispositivo</button></form>
          <p><a href='/status'>Ver estado JSON</a> · <a href='/logout'>Desconectar cuenta</a></p>
        """
        body = f"""<!doctype html><html lang='es'><meta charset='utf-8'><meta name='viewport' content='width=device-width'><title>GTA6-FM Spotify Bridge</title>
        <style>body{{font:16px system-ui;background:#101410;color:#eee;max-width:760px;margin:40px auto;padding:0 20px}}h1{{color:#1ed760}}.card{{background:#1b241d;border:1px solid #344437;border-radius:14px;padding:22px}}.ok{{color:#1ed760}}.warn{{color:#ffc857}}select,button,.btn{{padding:12px;border-radius:8px;border:0;margin:6px 0}}button,.btn{{background:#1ed760;color:#071008;font-weight:700;text-decoration:none}}select{{width:100%;background:#303a32;color:white}}small{{color:#aaa}}</style>
        <h1>GTA6-FM · Spotify Connect</h1><div class='card'>{auth_html}{device_html}<p><small>Bridge local · UDP {UDP_PORT} · HTTP solo en este PC</small></p>{'<p class="warn">'+html.escape(error_text)+'</p>' if error_text else ''}</div></html>"""
        return self._send(200, body)

    def do_POST(self):
        if urllib.parse.urlparse(self.path).path != "/select":
            return self._send(404, "Not found")
        length = min(int(self.headers.get("Content-Length", "0")), 4096)
        form = urllib.parse.parse_qs(self.rfile.read(length).decode("utf-8", "replace"))
        device_id = (form.get("device_id") or [""])[0]
        try:
            BRIDGE.choose_device(device_id)
            self.send_response(303)
            self.send_header("Location", "/")
            self.end_headers()
        except SpotifyError as exc:
            self._send(400, html.escape(f"{exc.code}: {exc.message}"))


class UDPHandler(socketserver.BaseRequestHandler):
    def handle(self):
        raw, sock = self.request
        try:
            text = raw.decode("utf-8", "replace").strip()
            key, sep, command = text.partition("|")
            if not sep or not secrets.compare_digest(key, str(CFG.get("bridge_key", ""))):
                return
            response = BRIDGE.command(command)
            sock.sendto(response.encode("utf-8")[:1300], self.client_address)
        except Exception as exc:
            try:
                sock.sendto(f"ERR|BRIDGE_ERROR|{str(exc)[:160]}".encode("utf-8"), self.client_address)
            except OSError:
                pass


def main():
    if not CFG.get("client_id"):
        print("[setup] Edita spotify_bridge.json y coloca tu Spotify Client ID.")
    print(f"[bridge] Panel: http://{HTTP_HOST}:{HTTP_PORT}")
    print(f"[bridge] UDP: {UDP_HOST}:{UDP_PORT}")
    print(f"[bridge] Clave para /data/gta6-fm/spotify.txt: {CFG.get('bridge_key')}")
    print("[bridge] No publiques esta clave ni expongas el puerto UDP a Internet.")
    udp = socketserver.ThreadingUDPServer((UDP_HOST, UDP_PORT), UDPHandler)
    udp.daemon_threads = True
    thread = threading.Thread(target=udp.serve_forever, daemon=True)
    thread.start()
    try:
        ThreadingHTTPServer((HTTP_HOST, HTTP_PORT), WebHandler).serve_forever()
    except KeyboardInterrupt:
        print("\n[bridge] Cerrando...")
    finally:
        udp.shutdown()
        udp.server_close()


if __name__ == "__main__":
    main()
