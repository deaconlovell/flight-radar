# Flight Radar — Product & Build Spec

A desk-sized "flight radar" that shows live aircraft around a home location on a round display
behind a glass dome, controlled by a single rotary knob. It is intended as a **gift**: the
recipient must be able to set it up and use it without a computer or any technical knowledge.

Build it in the stages at the end. Stop after each stage so the hardware can be tested.

---

## 1. Hardware (already built and wired — do not change pins)

| Part | Details |
|---|---|
| MCU | **ESP32-S3 SuperMini** (ESP32-S3FH4R2: 4 MB flash, 2 MB PSRAM, native USB-C). Verify flash/PSRAM at boot and print them. |
| Display | 1.28" round **GC9A01**, 240×240, SPI. **No backlight pin** — always on, cannot be dimmed. |
| Input | **EC11** rotary encoder with push switch. Common pins to GND, internal pull-ups. |
| Cover | 33.8 mm **hemispherical glass cabochon** over the display. It magnifies the centre and distorts the outer ~15 px. All text and important UI must stay inside a **~190 px diameter safe circle**. |

Pins (`config.h`):

```
TFT_SCLK 4   TFT_MOSI 6   TFT_CS 7   TFT_DC 5   TFT_RST 10   (no MISO, no BL)
ENC_A 1      ENC_B 2      ENC_SW 8   (active low)
```

- Encoder direction must be reversible in settings (A/B swap in software).
- EC11 parts differ in pulses per detent. Stage 1 must check this so **one click = one step**, and make
  it configurable.
- The S3 SuperMini has an onboard RGB LED (believed to be WS2812 on GPIO48 — verify). Optional: use it
  as a subtle status light / red pulse for emergencies. It is inside the case, so it is low priority.

## 2. Toolchain & architecture

- PlatformIO, Arduino framework, ESP32-S3 board with **PSRAM enabled** (quad/QSPI PSRAM for the FH4R2 —
  pick the correct `board_build.arduino.memory_type` and confirm `psramFound()`), USB CDC on boot.
- **LovyanGFX** with a custom GC9A01 config. Use a full **16-bit 240×240 sprite in PSRAM** as the frame
  buffer (double buffering, no flicker). Cache static layers (map, rings) in their own PSRAM sprite and
  only rebuild them when range/orientation/theme changes.
- **ArduinoJson v7** with a filter document; parse from the stream.
- HTTPS via `WiFiClientSecure` (start with `setInsecure()`, leave a TODO for root CAs).
- **Partition table**: 4 MB with **two OTA app slots + a LittleFS partition** for map data and web assets.
  Report firmware size and remaining space each stage; if things get tight, tell me before cutting features.
- Structure: separate modules for display/UI, input, networking/fetch, aircraft store, map data, settings,
  web server. All tunables in `config.h`. No credentials or personal locations committed to the repo.
- Watchdog, automatic Wi-Fi reconnect, and self-restart after repeated unrecoverable failures.
- Print free heap and free PSRAM on the INFO screen and over serial.

## 3. Data

### Aircraft
- Primary: airplanes.live `GET https://api.airplanes.live/v2/point/{lat}/{lon}/{radius_nm}`
  (rate limit 1 req/s, non-commercial). Poll every ~8–10 s.
- Fallback: adsb.lol `GET https://api.adsb.lol/v2/lat/{lat}/lon/{lon}/dist/{radius_nm}`
  (same ADSBExchange v2 format).
- Fields: `hex, flight, r, t, desc, ownOp, year, alt_baro ("ground" or number), alt_geom, gs, track,
  baro_rate, squawk, category, lat, lon, seen, seen_pos, emergency`. Not every field is always present —
  check a live response and handle missing ones.
- Compute distance and bearing from home yourself (haversine).
- Keep at most the **nearest ~80 aircraft**. Drop any with `seen_pos` > 60 s.
- **Smooth motion (must-have)**: between polls, dead-reckon every aircraft forward using `gs` + `track` at
  the display frame rate, and ease toward the new reported position when fresh data arrives (no jumps).
- Keep a short **position history per aircraft** (e.g. the last 20–30 reported points) for trails.

### Routes (selected aircraft only)
- Use adsb.lol's route lookup (the `routeset` endpoint — check the docs at `api.adsb.lol/docs` for the
  exact request/response) with callsign + position. Only query for the aircraft the user opens in the
  info view; cache results by callsign.
- Routes are database guesses. If the API marks a route as not plausible, show it with a "?" or hide it.

### Friendly aircraft names
- Display order of preference: API `desc` (e.g. "BOEING 737-800", title-cased nicely) → built-in lookup
  table of common ICAO type codes → raw type code `t` → callsign.
- The raw broadcast data (callsign, ICAO type code, hex, registration) is **always** shown in the info view.

### Map data (stored in LittleFS)
- Write a **Python build script** (`tools/build_map.py`) that downloads public-domain **Natural Earth**
  data (coastlines, lakes, country borders, state/province borders; optionally major roads) and
  **OurAirports** (large and medium airports: ICAO/IATA code, name, lat/lon). It should simplify, quantize
  and pack them into a compact binary for LittleFS.
- The region is set by a bounding box at build time (default: North America). Print the pack size.
  Keep it within the LittleFS budget.
- Render with a local azimuthal/equirectangular projection centred on home, clipped to the current
  range, rotated by the facing direction.

## 4. First-time setup (must be gift-friendly)

1. **On first boot**, the display shows a welcome message and a **QR code that joins the setup Wi-Fi**
   ("FlightRadar-Setup"), plus the network name in text for phones that can't scan.
2. A **captive portal** opens on the phone with:
   - Wi-Fi network (scan list) + password. Explain that the device needs a **2.4 GHz** network (the
     ESP32 can't join 5 GHz-only networks), and show a helpful message if the connection fails.
   - **Location**, with three ways to enter it:
     a. **Address search**: type an address or city and tap *Find*. The device looks it up once it is online
        (OpenStreetMap Nominatim, one search per tap, proper User-Agent, no as-you-type autocomplete —
        their policy forbids it). Show up to 5 matches to pick from. In the captive portal the phone has no
        internet, so the device saves the text and resolves it after joining Wi-Fi, then shows the
        result on screen to confirm. On the home-network settings page, search can run immediately
        and show results right away.
     b. **Paste coordinates** in one field, as copied from Google Maps ("41.8781, -87.6298"). Parse leniently.
     c. **Approximate from internet connection** (IP geolocation), clearly labelled as approximate.
   - Units: distance (nm / mi / km), altitude (ft / m), speed (kt / mph / km/h).
3. After joining Wi-Fi, a **short on-device wizard** (knob-driven) walks through:
   - Confirm location (shows the found place name).
   - **Facing direction** (see §6).
   - **Ground aircraft** visibility and style (see §5.4).
   - Theme.
   - Finish: show the settings page address `http://flightradar.local` and the IP, with a QR code.
4. **Factory reset**: a button on the web page, and an item in Settings that needs a confirm press
   (and a 10-second hold as a fallback if Settings is unreachable).
5. If saved Wi-Fi fails for ~2 minutes, show a clear on-screen message and reopen the setup portal while
   still retrying the saved network.

## 5. Screens & controls

Global rules:
- **Long press** (~700 ms) **always opens the menu**, from any screen. Long press while the menu is open
  closes it and returns to where you were. Short press = select/confirm.
- Leaving a screen is done through the menu (it has a RADAR/home item) or through a **‹ Back** item at the
  top of every list (Settings, Filters and similar).
- Menus and settings screens return to the **Radar** after **60 s idle**. Aircraft-tracking mode
  never times out.
- Every screen keeps text inside the safe circle.

### 5.1 Radar (home screen)
- You at the centre. Up = the configured facing direction (north-up if not set). A small **N** marker on
  the rim shows true north. Range rings with a range label. Optional sweep line (per theme).
- Aircraft are drawn as triangles rotated to their track and coloured by altitude band (per theme).
- **Rotate**: change range through **2 / 5 / 10 / 25 / 50 / 100 nm** (shown in the chosen units).
  Redraw immediately; refetch shortly after turning stops, still respecting the rate limit.
- **Short press**: cycle **visual layers**, showing the layer name briefly on screen:
  1. Radar only
  2. + Map outlines (coastlines, borders, lakes)
  3. + Airports (dots + codes, de-cluttered by range)
  4. + Aircraft labels (callsign or friendly name, de-cluttered)
  5. + Trails for all aircraft (faint)
  (Remember the last layer across reboots.)
- **Long press**: open the menu.
- Status indicator: small dot for fetch OK / stale / error / no Wi-Fi.

### 5.2 Menu (long press from the radar)
- A row/arc of **icons** with the highlighted one boxed, and its **label text in a box underneath**.
  Rotate moves the highlight.
- Items: ◎ **RADAR** (home), ✈ **AIRCRAFT**, ⧩ **FILTERS**, 🎨 **THEMES**, ⚙ **SETTINGS**, ⓘ **INFO**.
  Short press selects. Long press closes the menu and returns to the previous screen.
  Draw the icons as simple vector shapes (no image assets needed).

### 5.3 AIRCRAFT (browse & inspect)
- Map/radar stays visible. **Rotate** cycles through all visible aircraft **in clockwise order by
  bearing** (so the knob "sweeps" around the dial), starting with the nearest.
- The selected aircraft gets an **outline ring** and a short **label**: friendly name if known, otherwise
  type code or callsign.
- **Selection trail (like mouse trails on a computer)**: when the highlight moves from one aircraft to the
  next, the outline ring glides quickly (~150–250 ms, eased) from the old aircraft to the new one, leaving
  a short fading comet-style trail behind it. This shows where the selection jumped, even on a busy screen.
  It is purely an animation of the highlight, not the aircraft's flight path.
- If the selected aircraft disappears, move to the next nearest one; don't jump back to the radar.
- **Short press** opens the **info view**:
  - Page 1: friendly name, callsign, route (if known, e.g. "ORD → DEN"), altitude with a climb/descent
    arrow, ground speed, heading, distance and bearing from home.
  - Further pages/scroll (rotate): registration, ICAO type code, hex, operator (`ownOp`), year,
    squawk, vertical rate, category, data age.
  - Rotate scrolls, short press goes back to browsing, long press opens the menu.
- Never times out.

### 5.4 FILTERS
- Altitude min/max.
- **Ground aircraft**: visibility = *Always*, *Never*, *Auto* (shown only at ranges ≤ 10 nm), or
  *Alternate* (fades in and out every few seconds). Style = *Faded*, *Outline only*, or *Small dot*.
- Category toggles where data allows (airliners/large, light aircraft, helicopters, other).
- "Emergencies only" quick toggle.

### 5.5 THEMES
- Each theme sets background, rings, sweep, map lines, airports, altitude colour bands, text, highlight,
  trail and emergency colours, plus whether the sweep is shown.
- Themes: **Day**, **Night** (very dark, low-glare reds/dim colours — the backlight can't dim, so keep
  bright pixels minimal), **Vintage Phosphor** (green on black with afterglow/persistence on the sweep),
  **Amber CRT**, **USA** (red/white/blue), **Ocean**, **High Contrast**. Easy to add more.
- Preview live as you rotate. Short press applies.
- **Auto night mode**: optionally switch to a chosen night theme between sunset and sunrise, computed
  from the location and NTP time (timezone set automatically from the location if practical,
  otherwise selectable).

### 5.6 SETTINGS (on device)
- Facing direction (re-run the guided step).
- Units, default range, encoder direction, auto night mode, sweep on/off, data refresh interval.
- Show web settings QR / address.
- Wi-Fi reset, factory reset (with confirm).

### 5.7 INFO
- IP address, `flightradar.local`, Wi-Fi SSID and signal, last fetch time and source (primary/fallback),
  aircraft count (total and visible), uptime, firmware version, free heap and PSRAM.
- Credits: "Aircraft data: airplanes.live / adsb.lol · Map: Natural Earth, OurAirports".

### 5.8 Emergencies
- Aircraft squawking **7500 / 7600 / 7700** (or with the `emergency` field set) **flash red** on every
  screen, whatever the filters. In AIRCRAFT mode, show the meaning ("RADIO FAILURE", etc.).
  Nothing else on the display should flash red.

## 6. Facing direction (explain it very clearly — the user is not technical)

Definition: the compass direction you face **while standing in front of the radar looking at the
screen**. "Up" on the screen then points the same way as "straight ahead" in the room, like holding up a
map that matches the view out of the window.

The **knob is the primary method**. Don't try to read the phone's compass sensor from the web page (it
needs HTTPS, which the device can't offer). Plain-language instructions and a tiny diagram on the device
and the web page:
1. **Turn the knob (primary)**: the screen shows the map outlines and nearest airport with a big arrow and
   N/NE/E… labels. "Turn the knob until the map matches the room, then press." If map data isn't
   available for the area, dial in by compass points instead.
2. **Type a number (optional, web page only)**: "Stand in front of the radar, hold your phone flat pointing
   at it, open the Compass app and enter the number shown."
3. **Skip** → north-up.

## 7. Web settings page (`http://flightradar.local` + IP)

- Mobile-first, clean single page with sections mirroring the device: Location (address search with
  pick-from-results, paste coordinates, approximate), Facing direction (with the compass explanation),
  Units, Ground aircraft, Filters, Theme (with colour swatches), Auto night, Advanced (refresh interval,
  encoder direction), **Firmware update (OTA upload)**, Wi-Fi reset, Factory reset.
- Changes apply live without a reboot where possible.
- Served from flash (LittleFS or embedded gzip). No external CDNs (works offline in the captive portal).

## 8. Stages (stop after each one for hardware testing)

Use git: initialise a repo in stage 1 and commit at the end of each stage, so any stage can be rolled back.

1. **Bring-up**: project skeleton, PSRAM/flash check, display test (safe circle overlay, rings, text,
   rotating triangle, theme colour swatches), encoder test (count, direction, short/long press) on screen
   and over serial.
2. **UI framework**: screen/state manager, radar, menu with icons, layer cycling, themes — all with
   **simulated aircraft** (moving fakes) so the UI can be judged before networking.
3. **Setup & settings**: QR welcome, captive portal, NVS settings, address search/paste/approximate,
   on-device wizard, facing direction, web settings page, factory reset, mDNS, OTA.
4. **Live data**: fetch/parse/fallback, aircraft store, smooth motion, trails, filters, ground handling,
   emergencies, INFO screen.
5. **AIRCRAFT mode**: clockwise browsing, outline + label, info pages, routes, friendly names.
6. **Map layers**: build script, LittleFS pack, map/airport rendering, auto night mode.
7. **Polish**: performance (target ≥ 30 fps on the radar), de-cluttering, long-run stability test
   (24 h), and a one-page plain-English quick-start text for the gift recipient.

After each stage, list exactly what to check on the hardware, and give the PlatformIO commands to build,
upload (firmware + filesystem when relevant) and monitor.
