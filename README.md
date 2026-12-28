# Finagotchi Firmware

## Hardware targets

| Env | Board | Chip | Core |
|---|---|---|---|
| `pcb-v23` | PCB V2.3 / V2.4 (current, batch 1) | ESP32-C5-WROOM-1-N16R8 | Arduino-ESP32 3.3 (pioarduino), NimBLE |
| `pcb-v1` | PCB v1 | ESP32-S3-WROOM-1-N8R2 | Arduino-ESP32 2.x, Bluedroid |
| `esp32-s3` | breadboard | ESP32-S3 DevKitC | Arduino-ESP32 2.x, Bluedroid |
| `esp32-s3-sim` | Wokwi simulator | ESP32-S3 | never flashed to hardware |

Build and flash PCB V2.3 through `tools/pio-c5.sh`, which gives it its own
PlatformIO core dir (`~/.platformio-c5`; the C5 and S3 platforms install
packages under the same names) and build dir (`.pio/build-c5`; PlatformIO
wipes a shared one when the core dir changes). PlatformIO must run on
Python 3.10+ (`PIO=/path/to/pio` picks one):

```sh
tools/pio-c5.sh run -e pcb-v23 -t upload
tools/pio-c5.sh device monitor -b 115200
```

Pins live in `src/board.h` (V2.3 values from the KiCad netlist). On V2.3
the BOOT button is Back (there is no separate cancel switch), and the SW5
slide switch powers the board on and off (there is no software ship mode). On the C5 the BLE stack is
NimBLE: the pairing requirement is set with the `*_AUTHEN` characteristic
properties, because NimBLE ignores `setAccessPermissions()`.

ESP32 Tamagotchi-style companion for the Finagotchi Solana savings-pet
app: 240×240 ST7789 TFT, BLE mirror of the pet (stage/mood/items/reactions),
day-based streaks, Wi-Fi provisioning over BLE, standalone cloud state sync
via a device token, battery gauge. See `BLE_PROTOCOL.md` for the wire
protocol, `HARDWARE_CONTRACT.md` for the app↔device↔API contract, and
`WIRING.md` for the hardware setup.

## Standalone cloud state sync (device token)

The device can keep showing authoritative pet state while the app is away,
without the app relaying anything:

1. **Pair** — in the app, the wallet calls `POST /device/pair` on the
   companion API (`https://api.finagotchi.app`), which mints a `fgd_…`
   device token. The API stores only a hash of it.
2. **Provision** — the app writes the token to the device over BLE as the
   optional third field of the provisioning payload
   (`<ssid>\n<passphrase>\n<deviceToken>`, encrypted writes only — see
   `BLE_PROTOCOL.md`). The device persists it in NVS (`fina`/`dtoken`).
3. **Sync** — while no app is connected, a sync task polls
   `GET <STATE_SYNC_URL>` (default
   `https://api.finagotchi.app/device/state`, overridable in
   `src/config.h`) every 60 s with `Authorization: Bearer <deviceToken>`
   and applies the compact JSON snapshot
   (`{"stage","sub","streak","mood","points","happy","upd"}`) through the
   same code path as a BLE state write. Unchanged polls cost no NVS writes;
   after 5 consecutive 401s the token is considered revoked and syncing
   stops until reboot.
   - `mood` arrives as an **app label** (`sad|sleeping|proud|happy|waiting`);
     the device maps `proud`→happy and `sleeping`→sleepy, and an empty or
     unknown label leaves the current mood untouched.
   - `upd` (server row update time, unix seconds) guards ordering: responses
     at or below the last applied revision are ignored, so a delayed older
     poll can never regress the pet. `upd: 0` means the server has no pet
     state row yet — the response is acknowledged but not applied (its
     defaults would reset the pet to a stage-1 egg).

Once a snapshot has been applied, the persisted `serverLinked` flag keeps
the demo auto-evolve and the local day-based streak tick off — the server
owns stage/streak. Devices without a token behave exactly as before.

### Prices

Independently of the state sync, each poll cycle also fetches **real
prices** over HTTPS: one batched call to the Jupiter Price API v3
(`https://api.jup.ag/price/v3?ids=<sol_mint>,<plan_mints...>` — note
`lite-api.jup.ag` is IPv6-only and unusable from the ESP32) gives real
on-chain DEX prices 24/7 for SOL/USD and every plan whose ticker has a
known xStock mint (mint table in `src/main.cpp`, sourced from the issuer's
`/api/v2/public/assets` API). xStock tickers without a known mint fall back
to the issuer's indicative quote
(`/public/assets/<symbol>/price-data` → `{"quote": <number|null>}`, null
while the market is closed — cached value kept). TLS is validated against
each provider's pinned roots (`src/price_root_ca.h`); a failed handshake
keeps the cached prices.

### Legacy DCA relay defines

`src/config.h` still carries `RELAY_HOST`/`DEVICE_ID` and the firmware
still contains the read-only DCA plan poll
(`GET http://<RELAY_HOST>/api/device/<DEVICE_ID>/dca`, CSV rows), but the
poll is **disabled by default** (`RELAY_POLL_ENABLED 0`, overridable in
`src/config.h`): no public server implements that endpoint, so it only
produced a silent 404 every 30 min. Re-enable it only if you run a relay
that implements the CSV contract. The BTN1 standalone "sync now" action
and the 30-min cycle still fetch prices and re-sync the clock regardless.
The token flow above is the supported standalone sync path.

- When the app reconnects over BLE, all polling pauses and the app is
  authoritative again (it may resend `dca:count:`/`dca:plan:` and any
  missed `dca:hit:` events).

## Releasing

Bump `FW_VERSION` in `src/version.h`, add `release-notes/<version>.md`, and
get both onto `main`. GitHub Actions tags `fw-v<version>`, builds the four
envs and publishes the release, which the web flasher picks up by itself.
Over-the-air updates also need the release's `manifest-snippet.json` entries
in the API's `data/firmware.json` (OTA.md §3).
