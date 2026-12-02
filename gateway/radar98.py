#!/usr/bin/env python3
"""Radar 98: ponte entre um tar1090 (e, opcional, uma API "adsb lab") e o RADAR98.EXE do Windows 98.

O Windows 98 não fala TLS moderno nem JSON; este programa busca os dados por HTTPS e oferece
um HTTP/1.0 bem simples, em windows-1252, uma linha por item, campos separados por TAB.

  GET /radar   ->  OK  agora  lat  lon  aeronaves  unicas_hoje  alcance_max_nm  erro
                   A   hex  voo  matricula  tipo  descricao  alt_ft  vel_kt  rumo  razao_ftmin
                       squawk  lat  lon  dist_km  azimute  visto_s  rssi  operador  pais  categoria  emergencia  raro
                   T   hex  lat,lon  lat,lon ...          (rastro, do mais antigo ao mais novo)
                   P   nome  lat  lon                       (lugares de referência, de places.txt)
  GET /foto?hex=HEX  ->  OK  fotografo  link  + "\r\n" + BMP 8 bits (180x120), ou NADA (sem foto), ou ESPERA
  GET /ping    ->  OK  Radar98

Fotos: planespotters.net, só da aeronave que o Radar 98 seleciona. Ficam em fotos/ (dados pelo tempo do
Cache-Control da API, imagem até 1 ano, como manda o servidor das miniaturas), com no máximo uma consulta a
cada 2 s e PHOTO_DAY_MAX por dia. Precisa do Pillow para converter o JPEG em BMP; sem ele, responde NADA.

raro: vazio, ou o motivo de a aeronave ser incomum: "militar" ou "interessante" (marcas do banco de dados
do tar1090), "tipo raro" (lista fixa: A380, 747, An-124, C-130...) ou "tipo pouco visto" (tipo visto em no
máximo 1 outro dia nos últimos 60; vale depois de 5 dias de aprendizado, guardado em tipos.json).

Campos vazios quando não há dado; alt_ft = "chao" para aeronave no solo. Só biblioteca padrão.
"""
import argparse
import collections
import json
import logging
import math
import os
import re
import threading
import time
import unicodedata
import urllib.error
import urllib.parse
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
log = logging.getLogger("radar98")
UA = {"User-Agent": "Radar98/1.0 (+https://github.com/eliel9012/radar98)"}

FETCH_EVERY = 4          # segundos entre leituras do aircraft.json (só enquanto alguém usa)
EXTRA_EVERY = 30         # segundos entre leituras da API extra (operador, país, resumo)
IDLE_AFTER = 120         # sem pedidos por este tempo, para de buscar
TRAIL_EVERY = 15         # segundos entre pontos do rastro
LEARN_EVERY = 600        # sem clientes, ainda lê o aircraft.json a cada 10 min para aprender os tipos
RARE_WINDOW = 60         # dias de histórico de tipos
RARE_LEARN_DAYS = 5      # dias com dados antes de avisar "tipo pouco visto"
NOTABLE_TYPES = {
    "A388", "B741", "B742", "B743", "B744", "B748", "B74S", "A124", "A225", "AN22", "IL76", "IL62", "IL96",
    "A3ST", "A337", "BLCF", "B52", "C5M", "C17", "C130", "C30J", "A400", "K35R", "E3TF", "MD11", "DC10",
    "DC87", "DC86", "CONC", "TU95", "TU16", "B1", "B2", "U2", "F14", "F15", "F16", "F18", "F22", "F35", "EUFI",
    "RFAL", "GRIF", "A10", "P8", "E6", "E767", "C2", "KC2", "C390", "E390",
}
TRAIL_POINTS = 16        # pontos guardados por aeronave (4 minutos)

PHOTO_API = "https://api.planespotters.net/pub/photos/hex/"
PHOTO_GAP = 2.0          # segundos entre pedidos ao planespotters
PHOTO_DAY_MAX = 300      # pedidos por dia, no máximo (API + miniaturas)
PHOTO_BACKOFF = 600      # pausa depois de 429 ou erro do servidor
PHOTO_KEEP = 1500        # miniaturas guardadas em disco
PHOTO_W, PHOTO_H = 180, 120


def to98(value):
    """Texto -> windows-1252, sem TAB nem quebra de linha."""
    out = []
    for char in str(value if value is not None else ""):
        if char in "\t\r\n":
            out.append(" ")
            continue
        try:
            char.encode("cp1252")
            out.append(char)
        except UnicodeEncodeError:
            plain = unicodedata.normalize("NFKD", char).encode("cp1252", "ignore").decode("cp1252")
            out.append(plain or "?")
    return "".join(out)


def get_json(url, timeout=8):
    with urllib.request.urlopen(urllib.request.Request(url, headers=UA), timeout=timeout) as response:
        return json.load(response)


def distance_bearing(lat0, lon0, lat1, lon1):
    p0, p1 = math.radians(lat0), math.radians(lat1)
    dl = math.radians(lon1 - lon0)
    a = math.sin((p1 - p0) / 2) ** 2 + math.cos(p0) * math.cos(p1) * math.sin(dl / 2) ** 2
    dist = 12742 * math.asin(min(1.0, math.sqrt(a)))
    y = math.sin(dl) * math.cos(p1)
    x = math.cos(p0) * math.sin(p1) - math.sin(p0) * math.cos(p1) * math.cos(dl)
    return dist, (math.degrees(math.atan2(y, x)) + 360) % 360


def num(value, fmt):
    return fmt % value if isinstance(value, (int, float)) else ""


class Radar:
    def __init__(self, source, extra, places, rarity=None, demo=False):
        self.rarity = rarity
        self.demo = demo
        self.source = source.rstrip("/")
        self.extra = extra.rstrip("/") if extra else ""
        self.places = places
        self.lock = threading.Lock()
        self.wake = threading.Event()
        self.last_request = 0.0
        self.receiver = None
        self.aircraft = []
        self.now = 0.0
        self.error = ""
        self.info = {}            # hex -> (operador, pais)
        self.summary = {}
        self.trails = collections.defaultdict(collections.deque)
        self.trail_at = 0.0
        self.extra_at = 0.0

    # --- busca em segundo plano ------------------------------------------------
    def fetch(self):
        if self.receiver is None:
            self.receiver = get_json(self.source + "/receiver.json")
        data = get_json(self.source + "/aircraft.json")
        aircraft = data.get("aircraft", [])
        now = time.time()
        with self.lock:
            self.aircraft, self.now, self.error = aircraft, data.get("now", now), ""
        if self.rarity:
            self.rarity.observe(aircraft)
        with self.lock:
            if now - self.trail_at >= TRAIL_EVERY:
                self.trail_at = now
                alive = set()
                for plane in aircraft:
                    if "lat" in plane and plane.get("seen_pos", 99) < 30:
                        trail = self.trails[plane["hex"]]
                        trail.append((plane["lat"], plane["lon"]))
                        while len(trail) > TRAIL_POINTS:
                            trail.popleft()
                        alive.add(plane["hex"])
                for gone in [h for h in self.trails if h not in alive]:
                    del self.trails[gone]

    def fetch_extra(self):
        if not self.extra:
            return
        info = {}
        for item in get_json(self.extra + "/api/live?limit=300").get("items", []):
            info[item.get("hex", "")] = (item.get("operator") or "", item.get("country") or "")
        summary = get_json(self.extra + "/api/summary")
        with self.lock:
            self.info, self.summary = info, summary

    def loop(self):
        while True:
            if time.monotonic() - self.last_request > IDLE_AFTER:
                self.wake.wait(LEARN_EVERY)      # acorda sozinho de vez em quando para aprender os tipos
                self.wake.clear()
            try:
                self.fetch()
            except Exception as error:  # noqa: BLE001 - mantém o último dado e mostra o erro
                with self.lock:
                    self.error = f"tar1090: {type(error).__name__}"
                log.warning("tar1090: %s", error)
            if time.monotonic() - self.extra_at >= EXTRA_EVERY:
                self.extra_at = time.monotonic()
                try:
                    self.fetch_extra()
                except Exception as error:  # noqa: BLE001 - a API extra é opcional
                    log.warning("extra: %s", error)
            time.sleep(FETCH_EVERY)

    # --- resposta ---------------------------------------------------------------
    def report(self):
        first = time.monotonic() - self.last_request > IDLE_AFTER
        self.last_request = time.monotonic()
        if first:
            self.wake.set()
            for _ in range(40):            # primeiro pedido depois de ocioso: espera o dado novo
                time.sleep(0.1)
                if self.now and time.time() - self.now < 10:
                    break
        with self.lock:
            rx = self.receiver or {}
            lat0, lon0 = rx.get("lat"), rx.get("lon")
            lines = [["OK", str(int(self.now or time.time())), num(lat0, "%.5f"), num(lon0, "%.5f"),
                      str(len(self.aircraft)), str(self.summary.get("today", {}).get("unique_aircraft", "")),
                      num(self.summary.get("max_range_nm"), "%.0f"), self.error]]
            for index, plane in enumerate(sorted(self.aircraft, key=lambda p: p.get("r_dst", 9999))):
                hexid = plane.get("hex", "")
                rare = self.rarity.reason(plane) if self.rarity else ""
                if self.demo and index < 2:          # --demo-alerts: 1ª em emergência, 2ª militar
                    plane = dict(plane, squawk="7700") if index == 0 else plane
                    rare = "militar" if index == 1 else rare
                alt = plane.get("alt_baro", "")
                alt = "chao" if alt == "ground" else num(alt, "%d")
                lat, lon = plane.get("lat"), plane.get("lon")
                dist = bearing = ""
                if isinstance(lat, (int, float)) and isinstance(lat0, (int, float)):
                    d, b = distance_bearing(lat0, lon0, lat, lon)
                    dist, bearing = "%.1f" % d, "%.0f" % b
                operator, country = self.info.get(hexid, ("", ""))
                rate = plane.get("baro_rate", plane.get("geom_rate"))
                lines.append(["A", hexid, (plane.get("flight") or "").strip(), plane.get("r", ""), plane.get("t", ""),
                              plane.get("desc", ""), alt, num(plane.get("gs"), "%.0f"), num(plane.get("track"), "%.0f"),
                              num(rate, "%d"), plane.get("squawk", ""), num(lat, "%.4f"), num(lon, "%.4f"),
                              dist, bearing, num(plane.get("seen"), "%.0f"), num(plane.get("rssi"), "%.1f"),
                              operator, country, plane.get("category", ""),
                              "" if plane.get("emergency") in (None, "none") else plane.get("emergency"), rare])
            for hexid, trail in self.trails.items():
                if len(trail) > 1:
                    lines.append(["T", hexid] + ["%.4f,%.4f" % point for point in trail])
        for name, lat, lon in self.places:
            lines.append(["P", name, "%.4f" % lat, "%.4f" % lon])
        return lines


class Photos:
    """Fotos do planespotters.net com cache em disco e freio de pedidos."""

    def __init__(self, folder):
        self.folder = folder
        os.makedirs(folder, exist_ok=True)
        self.lock = threading.Lock()          # um pedido de cada vez
        self.last = 0.0
        self.day = ""
        self.count = 0
        self.pause_until = 0.0
        try:
            from PIL import Image  # noqa: F401
            self.ok = True
        except ImportError:
            self.ok = False
            log.warning("fotos: Pillow não instalado, fotos desligadas")

    def _meta_path(self, hexid):
        return os.path.join(self.folder, hexid + ".json")

    def _ask(self, url):
        """Um pedido HTTP respeitando o intervalo e o limite do dia. Devolve (bytes, max_age) ou None."""
        today = time.strftime("%Y-%m-%d")
        if today != self.day:
            self.day, self.count = today, 0
        if time.time() < self.pause_until or self.count >= PHOTO_DAY_MAX:
            return None
        wait = self.last + PHOTO_GAP - time.monotonic()
        if wait > 0:
            time.sleep(wait)
        self.last = time.monotonic()
        self.count += 1
        try:
            with urllib.request.urlopen(urllib.request.Request(url, headers=UA), timeout=10) as response:
                match = re.search(r"max-age=(\d+)", response.headers.get("Cache-Control", ""))
                return response.read(), int(match.group(1)) if match else 3600
        except urllib.error.HTTPError as error:
            if error.code == 429 or error.code >= 500:
                self.pause_until = time.time() + PHOTO_BACKOFF
                log.warning("fotos: HTTP %s, pausa de %d s", error.code, PHOTO_BACKOFF)
            return None
        except Exception as error:  # noqa: BLE001 - rede: tenta outra hora
            log.warning("fotos: %s", error)
            return None

    def _prune(self):
        files = sorted((entry.stat().st_mtime, entry.path) for entry in os.scandir(self.folder) if entry.name.endswith(".bmp"))
        for _, path in files[:-PHOTO_KEEP]:
            os.remove(path)

    def get(self, hexid):
        """("ok", fotografo, link, bmp) | ("nada",) | ("espera",)"""
        if not self.ok or not re.fullmatch(r"[0-9a-f]{6}", hexid):
            return ("nada",)
        with self.lock:
            now = time.time()
            try:
                meta = json.load(open(self._meta_path(hexid), encoding="utf-8"))
            except (OSError, ValueError):
                meta = None
            if not meta or now > meta.get("expira", 0):
                answer = self._ask(PHOTO_API + hexid)
                if answer is None:
                    if not meta:
                        return ("espera",)
                else:
                    try:
                        photos = json.loads(answer[0]).get("photos") or []
                    except ValueError:
                        photos = []
                    first = photos[0] if photos else {}
                    meta = {"expira": now + answer[1], "id": str(first.get("id", "")),
                            "thumb": (first.get("thumbnail") or {}).get("src", ""),
                            "fotografo": first.get("photographer", ""), "link": first.get("link", "")}
                    json.dump(meta, open(self._meta_path(hexid), "w", encoding="utf-8"))
            if not meta.get("id") or not re.fullmatch(r"\d+", meta["id"]) or not meta.get("thumb", "").startswith("https://"):
                return ("nada",)
            image = os.path.join(self.folder, meta["id"] + ".bmp")
            if not os.path.exists(image) or now - os.path.getmtime(image) > 365 * 86400:
                answer = self._ask(meta["thumb"])
                if answer is None:
                    return ("espera",)
                self._convert(answer[0], image)
                self._prune()
            return ("ok", meta.get("fotografo", ""), meta.get("link", ""), open(image, "rb").read())

    @staticmethod
    def _convert(jpeg, path):
        import io
        from PIL import Image
        im = Image.open(io.BytesIO(jpeg)).convert("RGB")
        scale = max(PHOTO_W / im.width, PHOTO_H / im.height)    # preenche 180x120 e corta o que sobrar
        im = im.resize((max(PHOTO_W, round(im.width * scale)), max(PHOTO_H, round(im.height * scale))), Image.LANCZOS)
        left, top = (im.width - PHOTO_W) // 2, (im.height - PHOTO_H) // 2
        im = im.crop((left, top, left + PHOTO_W, top + PHOTO_H))
        im.convert("P", palette=Image.Palette.ADAPTIVE, colors=256).save(path + ".tmp", "BMP")
        os.replace(path + ".tmp", path)


class Rarity:
    """Marca aeronaves incomuns. Aprende os tipos de cada dia em tipos.json."""

    def __init__(self, path):
        self.path = path
        self.lock = threading.Lock()
        self.saved = time.monotonic()
        self.dirty = False
        try:
            data = json.load(open(path, encoding="utf-8"))
            self.days = list(data.get("dias", []))
            self.types = {k: list(v) for k, v in data.get("tipos", {}).items()}
        except (OSError, ValueError):
            self.days, self.types = [], {}

    def observe(self, aircraft):
        today = time.strftime("%Y-%m-%d")
        with self.lock:
            if not self.days or self.days[-1] != today:
                self.days.append(today)
                cutoff = time.strftime("%Y-%m-%d", time.localtime(time.time() - RARE_WINDOW * 86400))
                self.days = [d for d in self.days if d >= cutoff]
                for key in list(self.types):
                    self.types[key] = [d for d in self.types[key] if d >= cutoff]
                    if not self.types[key]:
                        del self.types[key]
                self.dirty = True
            for plane in aircraft:
                kind = plane.get("t")
                if kind:
                    dates = self.types.setdefault(kind, [])
                    if not dates or dates[-1] != today:
                        dates.append(today)
                        self.dirty = True
            if self.dirty and time.monotonic() - self.saved > 300:
                self.save()

    def save(self):
        self.saved = time.monotonic()
        self.dirty = False
        tmp = self.path + ".tmp"
        json.dump({"dias": self.days, "tipos": self.types}, open(tmp, "w", encoding="utf-8"))
        os.replace(tmp, self.path)

    def reason(self, plane):
        flags = plane.get("dbFlags") or 0
        if flags & 1:
            return "militar"
        if flags & 2:
            return "interessante"
        kind = plane.get("t") or ""
        if kind in NOTABLE_TYPES:
            return "tipo raro"
        if kind and len(self.days) >= RARE_LEARN_DAYS:
            today = time.strftime("%Y-%m-%d")
            if len([d for d in self.types.get(kind, []) if d != today]) <= 1:
                return "tipo pouco visto"
        return ""


def load_places(path):
    places = []
    if os.path.exists(path):
        for line in open(path, encoding="utf-8"):
            parts = line.strip().split(";")
            if len(parts) == 3 and not line.startswith("#"):
                try:
                    places.append((parts[0].strip(), float(parts[1]), float(parts[2])))
                except ValueError:
                    pass
    return places


def make_handler(radar, photos):
    class Handler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.0"

        def do_GET(self):  # noqa: N802 - nome exigido pelo http.server
            path, _, query = self.path.partition("?")
            if path == "/foto":
                hexid = urllib.parse.parse_qs(query).get("hex", [""])[0].lower()
                result = photos.get(hexid)
                if result[0] == "ok":
                    body = ("OK\t%s\t%s\r\n" % (to98(result[1]), to98(result[2]))).encode("cp1252", "replace") + result[3]
                else:
                    body = ("NADA\r\n" if result[0] == "nada" else "ESPERA\r\n").encode("ascii")
                self.send_response(200)
                self.send_header("Content-Type", "application/octet-stream")
                self.send_header("Content-Length", str(len(body)))
                self.send_header("Connection", "close")
                self.end_headers()
                self.wfile.write(body)
                return
            if path == "/radar":
                status, lines = 200, radar.report()
            elif path == "/ping":
                status, lines = 200, [["OK", "Radar98"]]
            else:
                status, lines = 404, [["ERRO", "rota desconhecida"]]
            body = "".join("\t".join(to98(f) for f in line) + "\r\n" for line in lines).encode("cp1252", "replace")
            self.send_response(status)
            self.send_header("Content-Type", "text/plain; charset=windows-1252")
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Connection", "close")
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, fmt, *args):
            log.debug("%s %s", self.address_string(), fmt % args)

    return Handler


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--bind", default=os.environ.get("RADAR98_BIND", "0.0.0.0"))
    parser.add_argument("--port", type=int, default=int(os.environ.get("RADAR98_PORT", "9871")))
    parser.add_argument("--source", default=os.environ.get("RADAR98_SOURCE", "https://radar.meulab.fun/data"),
                        help="pasta /data de um tar1090 (aircraft.json e receiver.json)")
    parser.add_argument("--extra", default=os.environ.get("RADAR98_EXTRA", "https://adsb.meulab.fun"),
                        help="API extra com /api/live e /api/summary (vazio para desligar)")
    parser.add_argument("--places", default=os.path.join(HERE, "places.txt"))
    parser.add_argument("--types", default=os.environ.get("RADAR98_TYPES", os.path.join(HERE, "tipos.json")),
                        help="histórico de tipos vistos (para o aviso de tipo pouco visto)")
    parser.add_argument("--demo-alerts", action="store_true", help="teste: põe a 1ª aeronave em 7700 e a 2ª como militar")
    parser.add_argument("--photos", default=os.environ.get("RADAR98_PHOTOS", os.path.join(HERE, "fotos")),
                        help="pasta do cache de fotos do planespotters")
    args = parser.parse_args()
    logging.basicConfig(level=logging.INFO, format="%(levelname)s %(message)s")
    radar = Radar(args.source, args.extra, load_places(args.places), Rarity(args.types), args.demo_alerts)
    threading.Thread(target=radar.loop, daemon=True).start()
    server = ThreadingHTTPServer((args.bind, args.port), make_handler(radar, Photos(args.photos)))
    server.daemon_threads = True
    log.info("Radar 98 em %s:%d, fonte %s", args.bind, args.port, args.source)
    server.serve_forever()


if __name__ == "__main__":
    main()
