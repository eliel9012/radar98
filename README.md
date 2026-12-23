# Radar 98

An ADS-B aircraft radar for **Windows 95 / 98 / ME** and **Windows NT 4.0 for PowerPC**, written in C89 for Win32 with
Open Watcom.
It shows live traffic from a [tar1090](https://github.com/wiedehopf/tar1090) receiver and is laid out like a
CD-ROM encyclopedia from around 2000: the map is an atlas plate, the list is the index, and every aircraft
has its own page.

*Português abaixo.*

![An aircraft's page, next to the index and the map](docs/radar98-main.png)

The screenshots are from Windows 95 at 800×600, with made-up traffic and a test drawing in place of the photo.

## How it works

```
radar.meulab.fun (tar1090 JSON) ─┐   HTTPS        plain HTTP/1.0, cp1252, TAB-separated
adsb.meulab.fun  (operator, ...) ─┴──► radar98.py ───────────────────────────► RADAR98.EXE
                                       (gateway)                              (Windows 98)
```

Windows 98 can't do modern TLS or parse JSON comfortably, so a tiny Python gateway
(`gateway/radar98.py`, standard library only, plus Pillow for aircraft photos) fetches the data and serves one text line per aircraft.
It also keeps short trails (16 points, one every 15 s) and only polls the sources while a client is
asking (it goes idle after 2 minutes).

`GET /radar` returns these lines:

| Line | Fields (TAB-separated) |
|------|------------------------|
| `OK` | unix time, receiver lat, lon, aircraft count, unique aircraft today, max range today (NM), source error |
| `A`  | hex, flight, registration, type, description, altitude ft (`chao` = on ground), speed kt, track, vertical rate, squawk, lat, lon, distance km, bearing, seen s, RSSI, operator, country, category, emergency, rare (1.2) |
| `T`  | hex, then `lat,lon` trail points, oldest first |
| `P`  | reference place name, lat, lon (from `gateway/places.txt`) |

`GET /foto?hex=e491a9` returns `OK<TAB>photographer<TAB>link`, CRLF, then a 180×120 8-bit BMP. It returns
`NADA` when there is no photo, or `ESPERA` when the photo can't be fetched right now.

The `rare` field (gateway 1.2) is empty or says why the aircraft is unusual:

- `militar` or `interessante`: the military and "interesting" flags (`dbFlags`) in tar1090's aircraft database
- `tipo raro`: a fixed list of uncommon types (A380, 747, An-124, C-130, fighters...)
- `tipo pouco visto`: a type seen on at most one other day in the last 60. The gateway learns which types
  are common in `gateway/tipos.json`. This reason starts after 5 days of data, and while no client is connected
  the gateway still reads `aircraft.json` every 10 minutes to keep learning.

`--demo-alerts` puts the first aircraft in squawk 7700 and marks the second as military, for testing.

### Aircraft photos (planespotters.net)

Photos come from the [planespotters.net](https://www.planespotters.net) public API, and only for the
aircraft you select. The gateway keeps the API within limits:

- It asks only 0.6 s after a selection settles, so moving through the list with the arrow keys sends nothing.
- Answers are cached in `gateway/fotos/`. The photo data is kept for as long as the API's `Cache-Control`
  allows (1 hour). The thumbnail is kept for up to a year, as the image server allows, and at most 1500 of them.
- It sends at most one request every 2 s and 300 a day (`PHOTO_DAY_MAX`). After an HTTP 429 or 5xx it pauses
  for 10 minutes.
- Requests carry a `User-Agent` with the project's URL, which the API requires.

The JPEG is converted to a BMP on the gateway (Pillow), so Windows 98 doesn't need a JPEG decoder. The
photographer's name is shown under every photo; the photos belong to their photographers.

## Client features

- **Home page** with shortcuts: the map, the nearest aircraft, the highest one, search.
- **Atlas map**: paper background, a latitude/longitude grid, range rings, compass marks and home at the
  centre. Aircraft are small planes rotated by track and coloured by altitude (tar1090 palette, red for
  7500/7600/7700), with callsign + flight level labels that avoid overlapping, trails and reference cities.
  It has no coastlines or state borders.
- Range 10–600 km with `+`/`-`, the mouse wheel or the on-map buttons.
- **Index** ("Localizador"): search by flight, registration, type, operator, country, squawk or hex, and filter
  by airborne, on the ground, emergencies and rare aircraft, or within the map's range. Sort by any column.
- **Aircraft**: registration, ICAO hex, speed (kt and km/h), track, vertical rate, squawk, distance and
  bearing, position, category, signal, operator and country, plus a photo of the aircraft from
  planespotters.net with the photographer's name. Back and forward go through the aircraft you opened.
- **Alerts**: when an aircraft in emergency (7500/7600/7700) or a rare aircraft appears, Radar 98 beeps, flashes
  the window if it's in the background and shows a banner on the map. Click the banner to open the aircraft's
  page, or × to dismiss it; it goes away by itself after a minute. Each aircraft alerts once per session.
- When the gateway stops answering, the map keeps the last traffic and says so.
- Fits 640×480 and works in 256 colours, with its own palette instead of dithering. In windows narrower than
  700 pixels, opening an aircraft folds the index away.
- Auto refresh (5 s by default). Owner-drawn and double-buffered, so it doesn't flicker.
- Settings in `RADAR98.INI` next to the EXE (see `client/RADAR98.INI.example`).

| Key | Action |
|-----|--------|
| `F3`, `Ctrl+F` or `Alt+L` | search |
| arrows, `PgUp`/`PgDn`, `Enter` | move through the index, open the aircraft |
| `Alt+Left` / `Alt+Right` | previous / next aircraft |
| `+` / `-` | zoom |
| `Tab` / `Shift+Tab` | next / previous panel or button |
| `Alt+A`, `E`, `C`, `J`, `T`, `I` | File, View, Sort, Help, filter, home page |
| `L` / `G` | show or fold the index / the aircraft |
| `R` / `T` / `C` / `V` | trails / labels / cities / alerts on or off |
| `A` | open the aircraft in the alert |
| `F5` / `F1` / `Esc` | refresh now / about / close the aircraft or clear the search |

All artwork is original and drawn with GDI calls; there are no bitmaps in the program apart from its icon.

![Home page](docs/radar98-home.png)

![Emergency alert banner](docs/radar98-alert.png)

![Zoomed to 50 km, with trails](docs/radar98-zoom.png)

![640×480 in 256 colours](docs/radar98-640x480-256.png)

The review of the old interface that led to version 2.0 is in [docs/revisao-ui.md](docs/revisao-ui.md) (in Portuguese).

## Running the gateway

```sh
python3 gateway/radar98.py --port 9871
# options: --source https://host/data (tar1090) --extra https://host (or "" to disable) --bind 0.0.0.0
#          --photos /folder/for/photo/cache
```

For photos, install Pillow (`sudo apt install python3-pil`). Without it, the client shows "Sem foto".

On a Raspberry Pi without root, crontab is enough (`start.sh` uses `flock`, so it never runs twice):

```
@reboot sleep 20; $HOME/radar98/start.sh
*/5 * * * * $HOME/radar98/start.sh
```

Then point `Host`/`Port` in `RADAR98.INI` at that machine.

## Building the client

```sh
WATCOM=/path/to/open-watcom-v2 ./client/build.sh      # Linux or macOS
```

or `BUILDOW.BAT` on Windows with Open Watcom set up. It builds with zero warnings at `-w4`.
`client/mkicon.py` regenerates the icon. Source files are cp1252 with CRLF line endings.

### Windows NT 4.0 PowerPC

```sh
WATCOM=/path/to/open-watcom-v2 ./client/ntppc/build.sh      # client/ntppc/build/RADAR98.EXE
```

The same `RADAR98.C`, built without any Microsoft tool: GCC from the `devkitpro/devkitppc` container (docker) compiles it as
little-endian PowerPC against Open Watcom's Windows headers, and `elf2pe.py` turns the result into an NT program. `crt.c` holds
the few C library functions it needs, so the program imports only KERNEL32, USER32, GDI32 and WSOCK32.

NT starts every 8-byte argument (a `POINT` by value, a `double`, an `__int64`) in an odd register, r3 to r9; GCC does not. When a
call to Windows needs one, handle it in `main.c`, as `PtInRect` is.

Tested in NT 4.0 (Portuguese) under the Ptolemy emulator at 1024×768, with live traffic; not on a real PowerPC machine.

![Radar 98 in Windows NT 4.0 for PowerPC](docs/radar98-nt4-ppc.png)

---

# Radar 98 (português)

Radar de aviões ADS-B para **Windows 95 / 98 / ME** e **Windows NT 4.0 PowerPC**, em C89/Win32. Mostra o tráfego ao
vivo de um receptor [tar1090](https://github.com/wiedehopf/tar1090) como uma enciclopédia em CD-ROM de uns
2000: o mapa é uma folha de atlas, a lista é o localizador e cada avião tem uma página.

## Como funciona

O Windows 98 não fala o TLS de hoje, então um gateway pequeno em Python (`gateway/radar98.py`, só
biblioteca padrão) busca `aircraft.json` e `receiver.json` do tar1090 (radar.meulab.fun), mais
operador, país e o resumo do dia da API do adsb.meulab.fun, e devolve texto simples em windows-1252,
uma linha por avião, campos separados por TAB (tabela acima). Ele guarda rastros curtos e só busca
dados enquanto algum cliente está usando.

### Fotos (planespotters.net)

Ao selecionar um avião, o painel mostra a foto dele no planespotters.net, com o nome do fotógrafo. Para
não passar do limite da API:

- O programa só pede depois de 0,6 s parado na mesma aeronave, então andar pela lista com as setas não gera pedidos.
- O gateway guarda tudo em `gateway/fotos/`. Os dados da foto valem pelo tempo do `Cache-Control` da API
  (1 hora), e a miniatura vale até um ano. Ficam guardadas no máximo 1500.
- Ele faz no máximo um pedido a cada 2 s e 300 por dia. Depois de um erro 429 ou 5xx, para por 10 minutos.

O gateway converte o JPEG em BMP com o Pillow, então o 98 não precisa decodificar JPEG.

## Avisos

Quando aparece um avião em emergência (7500, 7600, 7700) ou um avião raro, o programa apita, pisca a janela
se ela estiver atrás de outras e mostra uma faixa no mapa. Clique na faixa para abrir a página do avião, ou no ×
para fechar; ela some sozinha depois de um minuto. Cada avião avisa uma vez por sessão, e `V` liga ou desliga.

O gateway decide o que é raro: marca militar ou "interessante" do banco do tar1090, uma lista fixa de tipos
incomuns (A380, 747, An-124, C-130, caças...) e, depois de 5 dias aprendendo em `gateway/tipos.json`, tipos
vistos em no máximo 1 outro dia nos últimos 60.

## O programa

- **Página inicial** com atalhos: mapa, avião mais próximo, avião mais alto, busca.
- **Mapa de atlas** com grade de latitude e longitude, anéis de distância, rosa dos ventos, a casa no centro e
  aviões girados pelo rumo, coloridos pela altitude (vermelho em emergência), com rótulos, rastros e cidades.
  Não tem litoral nem divisas de estados.
- Alcance de 10 a 600 km com `+`/`-`, roda do mouse ou os botões no mapa.
- **Localizador**: procura por voo, matrícula, tipo, operador, país, squawk ou hex; filtra por em voo, no solo,
  emergências e raros ou dentro do alcance do mapa; ordena por qualquer coluna.
- **Aeronave**: matrícula, hex ICAO, velocidade, rumo, razão de subida, squawk, distância, posição, categoria,
  sinal, operador, país e a foto do avião. Voltar e avançar percorrem as aeronaves abertas.
- Se o gateway para de responder, o mapa fica com o último tráfego e avisa.
- Cabe em 640×480 e funciona em 256 cores, com paleta própria. Em janelas com menos de 700 pixels de largura,
  abrir uma aeronave recolhe o localizador.
- Atualiza sozinho (5 s) e `F5` atualiza na hora. As teclas estão na tabela acima e no `client/LEIAME.TXT`.
- Configuração no `RADAR98.INI`, na pasta do EXE.

O desenho é todo original. A revisão da interface antiga está em [docs/revisao-ui.md](docs/revisao-ui.md).

![Sobre](docs/radar98-about.png)

## Gateway

`python3 gateway/radar98.py --port 9871`. Sem root, o crontab acima basta. No Pi Zero Retro ele roda
como usuário comum e o Windows 98 o encontra em `192.168.78.1:9871` pela USB.

## Compilar

`WATCOM=/caminho/do/ow ./client/build.sh` no Linux ou no macOS, ou `BUILDOW.BAT` no Windows. Zero avisos com `-w4`.

Para o Windows NT 4.0 PowerPC: `WATCOM=/caminho/do/ow ./client/ntppc/build.sh` (precisa de docker). É o mesmo `RADAR98.C`,
compilado pelo GCC, sem ferramenta da Microsoft. Testado no emulador Ptolemy, não num PowerPC de verdade.

## Licença

MIT. © Copyright Eliel9012 2026.
