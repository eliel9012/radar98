#!/usr/bin/env python3
"""Radar 98: ponte entre um tar1090 (e, opcional, uma API "adsb lab") e o RADAR98.EXE do Windows 98.

O Windows 98 não fala TLS moderno nem JSON; este programa busca os dados por HTTPS e oferece
um HTTP/1.0 bem simples, em windows-1252, uma linha por item, campos separados por TAB.

  GET /radar   ->  OK  agora  lat  lon  aeronaves  unicas_hoje  alcance_max_nm  erro
                   A   hex  voo  matricula  tipo  descricao  alt_ft  vel_kt  rumo  razao_ftmin
                       squawk  lat  lon  dist_km  azimute  visto_s  rssi  operador  pais  categoria  emergencia
                   T   hex  lat,lon  lat,lon ...          (rastro, do mais antigo ao mais novo)
                   P   nome  lat  lon                       (lugares de referência, de places.txt)
  GET /ping    ->  OK  Radar98

Campos vazios quando não há dado; alt_ft = "chao" para aeronave no solo. Só biblioteca padrão.
"""
import argparse
import collections
import json
import logging
import math
import os
import threading
import time
import unicodedata
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
log = logging.getLogger("radar98")
UA = {"User-Agent": "Radar98/1.0 (+https://github.com/eliel9012/radar98)"}

FETCH_EVERY = 4          # segundos entre leituras do aircraft.json (só enquanto alguém usa)
EXTRA_EVERY = 30         # segundos entre leituras da API extra (operador, país, resumo)
IDLE_AFTER = 120         # sem pedidos por este tempo, para de buscar
TRAIL_EVERY = 15         # segundos entre pontos do rastro
TRAIL_POINTS = 16        # pontos guardados por aeronave (4 minutos)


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
    def __init__(self, source, extra, places):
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
                self.wake.wait()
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
            for plane in sorted(self.aircraft, key=lambda p: p.get("r_dst", 9999)):
                hexid = plane.get("hex", "")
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
                              "" if plane.get("emergency") in (None, "none") else plane.get("emergency")])
            for hexid, trail in self.trails.items():
                if len(trail) > 1:
                    lines.append(["T", hexid] + ["%.4f,%.4f" % point for point in trail])
        for name, lat, lon in self.places:
            lines.append(["P", name, "%.4f" % lat, "%.4f" % lon])
        return lines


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


def make_handler(radar):
    class Handler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.0"

        def do_GET(self):  # noqa: N802 - nome exigido pelo http.server
            path = self.path.split("?", 1)[0]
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
    args = parser.parse_args()
    logging.basicConfig(level=logging.INFO, format="%(levelname)s %(message)s")
    radar = Radar(args.source, args.extra, load_places(args.places))
    threading.Thread(target=radar.loop, daemon=True).start()
    server = ThreadingHTTPServer((args.bind, args.port), make_handler(radar))
    server.daemon_threads = True
    log.info("Radar 98 em %s:%d, fonte %s", args.bind, args.port, args.source)
    server.serve_forever()


if __name__ == "__main__":
    main()
