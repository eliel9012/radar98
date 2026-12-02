# Radar 98

An ADS-B aircraft radar for **Windows 95 / 98 / ME**, written in C89 for Win32 with Open Watcom.
It shows live traffic from a [tar1090](https://github.com/wiedehopf/tar1090) receiver on a radar scope,
with a sortable list and a details panel.

*Português abaixo.*

![Radar 98 with an aircraft selected](docs/radar98-main.png)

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

- Radar scope with range rings, compass marks, home at the centre, aircraft drawn as small planes
  rotated by track and coloured by altitude (tar1090 palette, red for 7500/7600/7700), callsign +
  flight level labels that avoid overlapping, trails and reference cities.
- Range 10–600 km with `+`/`-`, the mouse wheel or the on-scope buttons.
- Sortable list (flight, type, altitude, speed, distance, squawk): click a header, click again to reverse.
- Details: registration, ICAO hex, speed (kt and km/h), track, vertical rate, squawk, distance and
  bearing, position, category, signal, operator and country, plus a photo of the aircraft from
  planespotters.net with the photographer's name.
- Alerts: when an aircraft in emergency (7500/7600/7700) or a rare aircraft appears, Radar 98 beeps, flashes
  the window if it's in the background and shows a banner on the scope. Click the banner to select the aircraft,
  or × to dismiss it; it goes away by itself after a minute. Each aircraft alerts once per session. `V` (or
  View > Alerts) turns alerts on and off.
- Auto refresh (5 s by default), `F5` refreshes now. Owner-drawn, double-buffered, MS Sans Serif.
- Settings in `RADAR98.INI` next to the EXE (see `client/RADAR98.INI.example`).

![Aircraft photo from planespotters.net](docs/radar98-photo.png)

![Emergency alert banner](docs/radar98-alert.png)

![Zoomed to 50 km, with trails](docs/radar98-zoom.png)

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
WATCOM=/path/to/open-watcom-v2 ./client/build.sh      # Linux cross-compile
```

or `BUILDOW.BAT` on Windows with Open Watcom set up. It builds with zero warnings at `-w4`.
`client/mkicon.py` regenerates the icon. Source files are cp1252 with CRLF line endings.

---

# Radar 98 (português)

Radar de aviões ADS-B para **Windows 95 / 98 / ME**, em C89/Win32 com o Open Watcom. Mostra numa tela
de radar o tráfego ao vivo de um receptor [tar1090](https://github.com/wiedehopf/tar1090), com lista
ordenável e painel de detalhes.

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
se ela estiver atrás de outras e mostra uma faixa no radar. Clique na faixa para selecionar o avião, ou no ×
para fechar; ela some sozinha depois de um minuto. Cada avião avisa uma vez por sessão, e `V` liga ou desliga.

O gateway decide o que é raro: marca militar ou "interessante" do banco do tar1090, uma lista fixa de tipos
incomuns (A380, 747, An-124, C-130, caças...) e, depois de 5 dias aprendendo em `gateway/tipos.json`, tipos
vistos em no máximo 1 outro dia nos últimos 60.

## O programa

- Tela de radar com anéis de distância, rosa dos ventos, a casa no centro e aviões girados pelo rumo,
  coloridos pela altitude (vermelho em emergência), com rótulo de voo e nível de voo, rastros e cidades.
- Alcance de 10 a 600 km com `+`/`-`, roda do mouse ou os botões na tela.
- Lista ordenável por voo, tipo, altitude, velocidade, distância e squawk.
- Detalhes: matrícula, hex ICAO, velocidade, rumo, razão de subida, squawk, distância, posição,
  categoria, sinal, operador, país e a foto do avião.
- Atualiza sozinho (5 s), `F5` atualiza na hora; `R`, `T`, `C` e `V` ligam rastros, rótulos, cidades e avisos.
- Configuração no `RADAR98.INI`, na pasta do EXE.

![Sobre](docs/radar98-about.png)

## Gateway

`python3 gateway/radar98.py --port 9871`. Sem root, o crontab acima basta. No Pi Zero Retro ele roda
como usuário comum e o Windows 98 o encontra em `192.168.78.1:9871` pela USB.

## Compilar

`WATCOM=/caminho/do/ow ./client/build.sh` no Linux, ou `BUILDOW.BAT` no Windows. Zero avisos com `-w4`.

## Licença

MIT. © Copyright Eliel9012 2026.
