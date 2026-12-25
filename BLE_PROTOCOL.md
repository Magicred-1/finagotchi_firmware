# Finagotchi BLE Protocol

Device advertises as **`Finagotchi`**.

- Service: `0000f1a0-0000-1000-8000-00805f9b34fb`
- Characteristic: `0000f1a1-0000-1000-8000-00805f9b34fb` (READ + NOTIFY + WRITE + WRITE_NR — both write-with-response and write-without-response are accepted; **encrypted access only** — see below)
- Provisioning characteristic: `0000f1a2-0000-1000-8000-00805f9b34fb` (WRITE + WRITE_NR, **encrypted writes only** — see below)

## Pairing (required on first contact)

The device uses BLE Secure Connections with bonding and **requires MITM
protection** (`ESP_LE_AUTH_REQ_SC_MITM_BOND`) — Just Works is not accepted.
It has a screen, so it acts as "display only" (`ESP_IO_CAP_OUT`): on the
first state read/subscribe/write the phone initiates pairing, the device
generates and shows a 6-digit passkey on its screen
(`ESP_GAP_BLE_PASSKEY_NOTIF`), and the app must perform **passkey entry**.
After bonding, the link is encrypted. If the code is mistyped, the phone's
retry generates a fresh passkey and the device updates the display.
The device sets `ESP_BLE_SM_ONLY_ACCEPT_SPECIFIED_SEC_AUTH`, so a phone that
offers only Just Works (or Numeric Comparison) is refused outright.

BOTH characteristics require an **authenticated (MITM) encrypted** link
(`*_ENC_MITM` permissions — state: read + write; provisioning: write), so
an unauthenticated encrypted link cannot read state or write commands/
credentials. Up to 8 writes are queued, so `dca:count` + a burst of
`dca:plan` writes are no longer dropped while the device is busy. The phone
initiates pairing automatically on the first state read or subscribe — no
provisioning write is needed to trigger the passkey. The CCCD (0x2902)
descriptor keeps default permissions, so enabling notifications right after
bonding still works. On successful authentication the device immediately
pushes a fresh state snapshot.

### Two-minute connection window

Every cold boot opens a **120-second
connectable pairing window**. The Wi-Fi screen shows the remaining time.
Opening **Apps → Wi-Fi**, pushing the crown on that screen, or sending the
serial command `pair` starts a fresh window. No GATT payload changes are
required in the app.

When the window expires, an existing app connection stays up. With
`NEARBY_BLE=1`, subsequent advertising is scannable but non-connectable
(`ADV_TYPE_SCAN_IND`), so Nearby peers keep receiving scan responses while new
GATT connections are refused until another window is opened. Without Nearby,
advertising stops. This also applies to previously bonded phones reconnecting
after a disconnect. Saved Wi-Fi credentials and their normal auto-reconnect
behavior are unaffected.

If pairing fails with a previously-paired phone (`BLE pairing FAILED` on
the serial monitor), one side holds a stale bond: forget the device in the
phone's Bluetooth settings, then erase the device-side bonds. On a breadboard,
hold both buttons at boot. On PCB v1, hold only the crown push for 4 seconds
while the splash is visible; SW1 isn't required.

## Wi-Fi provisioning (first-time setup)

Credentials are provisioned **from the app**; there is no on-device typing.
The app's Wi-Fi form must let the user enter or confirm the SSID and password
because phone operating systems don't always expose the saved password. The
device's **Wi-Fi** row shows selectable camera-scannable download codes
(`finagotchi.app/android` → latest build, `finagotchi.app/ios` → TestFlight),
then reports pairing, joining, online, and failure states. The QR codes carry
only public app links, never credentials. Write to the provisioning
characteristic:

```
<ssid>\n<passphrase>[\n<deviceToken>]
```

UTF-8, newline separator (a newline appears in neither a WPA passphrase nor
a sane SSID). Constraints: ssid 1–32 chars, passphrase 8–63 chars (empty
passphrase = open network). Spaces are ordinary credential characters,
including spaces inside the SSID; neither field is trimmed or tokenized on
whitespace. The write is rejected by the stack unless the link is encrypted,
so pair first.

The **optional third field** is the companion-API device token (1–128 chars),
which enables standalone cloud state sync (see below). A legacy 2-field write
works unchanged and leaves any previously stored token untouched; a write
with a present-but-invalid token is rejected.

On receipt the device validates, persists the credentials (and token, if
present) in NVS (they override the compile-time `config.h` defaults from
then on), and immediately reconnects Wi-Fi. A status overlay on the screen
reports success/failure, and `PROV:` lines appear on the serial monitor.
BLE protects credentials in transit; NVS isn't encrypted by this firmware.
Devices that must resist physical flash extraction need the ESP32 flash/NVS
encryption provisioning process.

**Auto-push on connect:** the app now writes the phone's current Wi-Fi
credentials (2-field payload) on *every* BLE connect, not just first-time
setup. To keep that cheap, the firmware compares the incoming ssid+pass
against the stored NVS values before touching the radio: if both match, the
write is a no-op — no `WiFi.disconnect()`, no ~10 s rejoin — and the screen
shows an "Already on \<ssid\>" overlay instead. A token field, if present,
is still persisted even when the credentials are unchanged, so token
rotation keeps working; a 2-field write never touches the stored device
token. If the credentials differ, the behavior is unchanged: persist
everything and reconnect.

> The 3-field payload can reach ~226 bytes — the firmware now requests MTU
> 256; the app must still complete the MTU exchange (automatic on iOS,
> `requestMTU(256)` on Android) or the write will truncate.

### Serial provisioning (app-less fallback)

Native USB and UART0 accept the same two-field payload through a two-line
command. Open a 115200-baud monitor, enter `wifi:` followed by the complete
SSID on the first line, then the password on the second line:

```
wifi:Full SSID With Spaces
thePassword
```

Everything after `wifi:` is the SSID and the whole second line is the
password, so spaces are preserved. Close the app or disable Bluetooth during
a serial-only test so its automatic BLE provisioning cannot replace the
manual attempt. Serial diagnostics report lengths, edge-space flags and
non-printable-byte counts, never the password.

Joins are serialized so a background poll cannot restart the WPA handshake
during provisioning. A central scheduler retries saved credentials every
10 seconds while offline, whether the app is connected or not, so leaving and
returning to the access point's range recovers without another provisioning
write. After a failed normal join, the device scans using an exact SSID
comparison and retries the strongest matching access point on its own
BSSID/channel. Disconnect reasons 2 (`AUTH_EXPIRE`) and 204
(`HANDSHAKE_TIMEOUT`) occur during router authentication; they are not SSID
space-parsing errors.

## Device -> App (read / notify)

Value is a UTF-8 string: `<stage>:<streak>:<mood>:<item>:<points>:<happy>[:<dcaCount>][:<subStage>][:fw:<version>]`

Example: `coinling:3:1:2:12500:87:0:5:fw:1.0.0`

Sent on connect and whenever any field changes, plus when the day-based
streak rolls over at midnight. The optional 7th field is `dcaCount`
(device-owned). The optional 8th field is `subStage` (1-12), which lets
the hardware show the full 12-stage evolution line while still rendering
one of the four base creature forms. The optional 9th field is the
firmware version (`fw:1.0.0`) — the app compares it against the API's
firmware manifest to offer an update (see `ota:start` below). Old apps
tolerate it absent; new apps must tolerate it absent (pre-OTA firmware).

> The string can exceed 20 bytes — the firmware requests MTU 256; the app
> must still complete the MTU exchange (automatic on iOS, `requestMTU(256)` on
> Android) or notifications will truncate at 20 bytes.

### `sync:req` (manual sync request)

When the user long-presses either breadboard button (or holds the PCB
crown) on the pet screen while the app is connected, the device
notifies the literal string `sync:req` instead of a
state snapshot (it never starts with a stage name, so old apps parse it as
garbage and ignore it). The app should respond by resending a full state
snapshot plus `dca:count:` / `dca:plan:` writes — the same payload it sends
on connect. While the app is disconnected, the same button press triggers
the standalone Wi-Fi sync (relay poll + price fetch) immediately instead of
waiting for the 30-minute cadence.

### `poke:req` (poke, device → app)

Sent just before `sync:req`, by the same gesture, while the app is connected:
holding the crown on the pet screen (PCB), or a long button press there
(breadboard). The device plays a reaction and shows a short line on its
own; the app makes its creature react too and sends nothing back. Older apps
ignore it.

### `wifi:ok:<ssid>` / `wifi:fail:<code>` (join result, device → app)

After a provisioning write the device reports the real join outcome as a
separate notification on the state characteristic (the app monitors it):

- `wifi:ok:<ssid>` — associated and got an IP
- `wifi:fail:ssid` — no AP with that name in range (NO_AP_FOUND)
- `wifi:fail:auth` — wrong password / handshake timeout family
  (AUTH_EXPIRE, 4WAY_HANDSHAKE_TIMEOUT, AUTH_FAIL, …)
- `wifi:fail:ip` — associated but no DHCP lease
- `wifi:fail:off` — no credentials configured, nothing attempted

Sent at the end of every provisioning-triggered reconnect attempt (also on
the credentials-unchanged path: `wifi:ok` when already online, otherwise one
rejoin is attempted and its result reported) and whenever a background poll
task's rejoin transitions to connected (`wifi:ok`). The device logs the raw
`WiFi.status()` + disconnect reason on the serial monitor as well
("WiFi: join failed, status=… reason=…"). Like the other `*:req`/`wifi:*`
strings, it never starts with a stage name, so old apps ignore it; after the
notification the device restores the state snapshot as the read value.

### `ota:status:<state>` (firmware update status, device → app)

Sent as a separate notification on the state characteristic (same mechanism
and old-app tolerance as `wifi:ok`/`wifi:fail` — it never starts with a
stage name; after the notification the device restores the state snapshot
as the read value) while an OTA check/update is in flight. States:

- `ota:status:idle` — an available update was aborted on the confirm screen
- `ota:status:checking` — a manifest check is running
- `ota:status:current` — the firmware is up to date (manifest answered 204,
  or echoed the running version)
- `ota:status:available:<version>` — an update exists; the on-device
  confirm screen is up (confirm = update, back/cancel = abort)
- `ota:status:scheduled:<version>` — the user confirmed; the device stores
  the manifest in NVS and **reboots into OTA mode** (BLE is down from this
  point — there are no download progress notifications)
- `ota:status:error:<reason>` — the check was refused/failed; reason is one
  of `battery` (< 40%), `wifi`, `http`, `manifest`

The download itself runs after the reboot in a minimal OTA mode (no BLE/LVGL
— see the firmware repo's OTA.md). On failure the device clears the pending
marker and reboots back into the old firmware untouched.

### `feed:req` (feed request, device → app)

Sent when the user activates **Feed pet** on the device's menu screen while
the app is connected. Same notify mechanism and old-app tolerance as
`sync:req`. The app is authoritative: it applies the feed (skipped for a
dead pet) and answers with `react:glow` immediately plus the resulting
`happy:` (debounced, only when happiness actually changed; points/streak do
not change on feed). The device plays a local jump reaction immediately so
it feels alive even before the answer lands; with no app connected it only
shows a "connect the app" toast.

### `dca:req` (open DCA request, device → app) — legacy

Older firmware sent this from an **Open DCA** menu row while the app was
connected, asking the app to open its DCA wizard/sheet. Current firmware
has no such row — plan creation lives on the device (portfolio →
**+ New plan** wheel, `dca:new:`), one obvious way to do one thing. Apps
may keep the handler for older firmwares; new firmware never sends it.

### `dca:pause:<i>` (pause/resume request, device → app)

Sent when the user confirms on a plan's **detail view** (breadboard long
press or PCB crown short-push) while the app is connected. `i` is the slot
index in the last pushed table (0–7). The app
toggles that plan active ↔ paused and rewrites the whole table back
(`dca:count:` + `dca:plan:` writes). The device applies an optimistic local
toggle (paused visuals right away) and the app's rewrite reconciles. With
no app connected it only shows a "connect the app" toast.

### `dca:new:<TICKER>:<amountSol>:<freqSec>` (create request, device → app)

Sent from the device's **+ New plan** create screen (trailing card on the
portfolio view) while the app is connected. `TICKER` is uppercase, ≤6
chars; `amountSol` a float; `freqSec` one of `86400` (daily), `604800`
(weekly), `2592000` (monthly). The app opens its DCA wizard prefilled so
the user can confirm and sign on the phone. There is no ack — the device
shows a "check the app" toast and returns to the portfolio view. With no
app connected it shows a "connect the app" toast and stays on the wheel.

### Field ids

**stage**: `egg` | `coinling` | `hodler` | `whale`

**mood** (emotion — order matches `expressions.ts`):

| id | mood |
|---|---|
| 0 | calm |
| 1 | happy |
| 2 | excited |
| 3 | waiting |
| 4 | sleepy |
| 5 | sad |

**item** (collectible — matches `PetAccessory.tsx`):

| id | item |
|---|---|
| 0 | none |
| 1 | crown |
| 2 | glasses |
| 3 | bowtie |
| 4 | halo |
| 5 | diamond |
| 6 | tshirt |

Unknown item ids degrade to `none` (0) rather than misrendering.

## App -> Device (write)

Write one command per write, or several separated by `;`.
The firmware requests MTU 256 on connect (automatic on iOS; call
`requestMTU(256)` on Android). If no MTU exchange happened, keep every
write ≤ 20 bytes — in particular send `points:` / `happy:` as their own
writes instead of batching them into the connect snapshot, or they will be
truncated away.

| Command | Effect |
|---|---|
| `stage:egg` / `coinling` / `hodler` / `whale` | Morph to stage (easeOutQuint) |
| `stage:<1-12>` | Numeric stage; maps to base shape (1 egg, 2-7 coinling, 8-9 hodler, 10-12 whale) |
| `substage:<1-12>` | Same as `stage:<1-12>`: sets the stage name and the matching base shape |
| `name:<1-24 chars>` | Set the pet name shown on the pet screen while the app is connected. Sent with every full sync and after renames; not persisted. Control characters and semicolons are replaced with spaces by the app. Long names need a negotiated payload large enough to hold the command |
| `mood:<0-5>` | Blend to emotion (0.45 s ease) |
| `item:<0-5>` | Equip collectible (instant) |
| `bg:<name>` | Set the sky: `default` / `aurora` / `sunset` / `midnight` / `galaxy` / `gold`, the app's backgrounds. Sent on connect and when the background changes. Optional — old apps never send it, unknown names are ignored. Persisted in NVS (`fina`/`bg`) |
| `care:<seconds>` | Time left on the app's care clock (0–604800): seven bars under the name and a "Care: N days left" line, counted down on the device. Sent on connect and when the timer changes. The end time is persisted (`fina`/`careEnd`) once the wall clock is known. Since 1.6.2 |
| `eat` / `eat:<TICKER>` | A meal eaten in the app: the pet eats a snack, or the token's coin. Since 1.6.2 |
| `wallet:<base58>` / `wallet:clear` | The owner's public Solana address (32-44 base58 characters, never a key) for the Wallet screen. Persisted in NVS (`fina`/`wallet`) and written only when it changes; anything that is not base58 is ignored. The app sends it after every full sync and sends `wallet:clear` for a signed-out or demo account. Provisioned devices also take it from the cloud sync (`"wallet"` in `GET /device/state`) |
| `look:<yaw>,<pitch>` | Steer gaze, degrees (yaw ±30, pitch ±25) |
| `look:off` | Resume idle gaze wander |
| `react:jump` / `spin` / `glow` / `dance` | Play a reaction animation |
| `points:<n>` | Set points (persisted in NVS, shown in the stats bar) |
| `happy:<0-100>` | Set happiness (persisted in NVS, shown in the stats bar) |
| `streak:<n>` | Set displayed streak (persisted in NVS; also stamps the day so the offline day check keeps it) |
| `<stage>:<streak>:<mood>:<item>:<points>:<happy>[:<dcaCount>][:<subStage>]` | Full state snapshot (same shape as the notify string) — sets everything at once; the optional trailing fields update the plan count and 12-stage sub-stage |
| `dca:count:<n>` | Declares that `n` (0–8) `dca:plan:` writes follow; all previous plan slots are wiped from NVS first |
| `dca:plan:<i>:<enabled>:<next_buy_epoch>:<amount>:<TICKER>:<buys>:<holdings>:<price_usd>` | Write plan slot `i` (0–7): enabled 0/1, next-buy unix epoch, amount in SOL (float), ticker (clamped to 6 chars), completed buys (int), holdings held (**float** — fractional tokens like `1.5`; sending an integer is fine), token unit price in USD (drives the price/valuation display; 0 when unknown). Current apps always send the 8th field; old firmware tolerates its absence. Paused plans arrive as `en=0, epoch=0` and render a PAUSED state (muted card, "PAUSED" on the detail view — never a countdown). A slot with price > 0 is marked app-priced: the device skips self-fetching that ticker's price (the app's quote is fresher; self-fetch stays the fallback for unpriced slots). Persisted in NVS, shown on the portfolio screen and the next-buy chip |
| `dca:clear` | Wipe all plan slots (RAM + NVS) |
| `dca:hit:<n>:<TICKER>` | A buy just executed: "+n TICKER" reward toast (app amber) + dance reaction + sparkle burst |
| `solusd:<rate>` | SOL/USD rate (float) for the portfolio amount unit toggle (USD ⇄ SOL); persisted in NVS (`finagotchi`/`solUsd`) |
| `epoch:<sec>` | Fallback wall-clock set (unix seconds). Only applied if NTP has never synced; ignored afterwards |
| `ota:start` | Start the firmware-update flow: battery/Wi-Fi guard, manifest check against the API, then the on-device confirm screen (the user still confirms on the device — confirm = update, back/cancel = abort). Progress is reported as `ota:status:<state>` notifications (see above). The device reboots into OTA mode for the actual download |

Writes may use write-with-response or write-without-response — the
characteristic exposes both properties. Writes with an unrecognized payload
are logged as `BLE: unknown command` on the serial monitor.

## DCA plan tracking

The device mirrors up to **8 DCA plans** from the app, persisted in NVS
(`finagotchi` namespace: `dcaCount` + `dca0`..`dca7` blobs) so they survive
reboots. When plans exist, a next-buy chip on the pet screen rotates one
plan every 4 s (cross-fade blend):

```
TICKER  $10.00  in 2d 14h
```

If a plan is past its epoch with no new buys it is marked **overdue**:
amber (warning) border + "overdue" text. If the wall clock was never
synced, the countdown shows `--` instead of garbage. Paused plans
(`en=0, epoch=0`) render muted with a "paused" label — never a countdown —
and are never overdue.

The breadboard uses two buttons: **left short = next**, **right short =
back**, and **either long = confirm/action**. Right short on the pet screen
opens the menu directly. On PCB v1, **crown rotation = previous/next**,
**short-push = immediate confirm**, and **long-push = back**. SW1/GPIO7 is
only an optional back alias. No flow requires a double-press.

A left short on the pet screen opens the full-screen **portfolio view**: a
header with total value (Σ holdings × price in USD, plus a SOL equivalent
when the `solusd:` rate is known), then one card per plan. Cards show the
actual token logo (or a procedural monogram), ticker, position value,
next-buy countdown and holdings/buy info. Navigation moves the light-blue
focus ring through the plans and **+ New plan**, automatically scrolling
the focused card into view. Confirm opens a plan's detail; next/back closes
it. Confirm on the detail toggles pause/resume (`dca:pause:<i>`, optimistic
local toggle). The menu's **Units** row explicitly switches USD ↔ SOL when
a SOL rate is available. Overdue cards are amber. While offline, the device
fetches prices itself over HTTPS (Jupiter Price API + xStocks `price-data`,
SOL/USD included) on the poll cadence, except slots the app priced itself.

Activating **+ New plan** opens three paged drums — Token, Amount
(0.01 / 0.05 / 0.1 / 0.25 SOL), Frequency (daily / weekly / monthly) — then
a summary. Next/rotation changes the option, confirm advances, and back
returns to the previous drum with its selected option still focused.
Confirm on **Create plan** sends `dca:new:`. Browsing and composing work fully
standalone; only the final send needs the app.

The **menu screen** is one scrollable list of twelve rows: **Feed**
(`feed:req`), **Play**, **Nearby**, **Portfolio**, **Wallet** (the owner's
address as a QR code; rotate or push flips the card to the address in full),
**Clothes**, **Mood**, **Sound** (one switch that mutes the buzzer and the
haptic motor together, saved in NVS `fina`/`mute`), **Units**, **Wi-Fi**
(pairing + Android/iOS app-download QR prompt), **Update**, and **Code lock**.
There is no ship mode: V2.3 boards have a hardware ON/OFF slide switch. Each
row keeps its name and current state in
separate bounded labels. Focused rows scroll into view and use a short spring
animation; a footer shows the active board's controls. Confirm runs the focused
row and back returns to the pet screen.

**Parental lock (optional).** The Code lock row opens a 4-digit code pad:
with no code stored it sets one (entered twice), with a code stored it
removes it after a matching entry. While a code is set the device boots
**locked**: the pet, feeding and every cosmetic screen stay free, but
the financial scope — the portfolio screen (plan detail and pause/resume
included), the create-plan wheel, and the Portfolio menu
row — requires the code (short press cycles the digit, long press
confirms, the back/cancel button abandons the pad; wrong entries reset with a
"wrong code" toast). While locked the screen cycle skips the portfolio
entirely (pet → menu → pet), so cosmetics stay reachable. One good code
unlocks the session until reboot. The code lives in NVS
(`fina`/`pinset`+`pin`) and never leaves the device — there is no BLE
command for it and the app is unaffected. Forgotten code: use the same boot
recovery as stale-bond reset (both breadboard buttons, or a 4-second crown
hold on PCB v1).

The notify/read snapshot gains an **optional 7th field** — the number of
active plan slots — an **optional 8th field** — the 12-stage
sub-stage index — and an **optional 9th field** — the firmware version
(`fw:<x.y.z>`):

```
<stage>:<streak>:<mood>:<item>:<points>:<happy>[:<dcaCount>][:<subStage>][:fw:<version>]
```

New firmware tolerates any optional field being absent; old firmware
ignores extra fields. The count is device-owned — the app may echo it back
in a snapshot write, where it is parsed but ignored. The sub-stage index
(1-12) controls the on-screen evolution badge and is independent of the
four base creature shapes. The version field is read-only — the firmware
never parses it from a snapshot write.

### Standalone mode (app disconnected)

While no app is connected, the device polls the read-only relay every
30 min over Wi-Fi (see `README.md` for the endpoint contract) and matches
CSV rows to cached plans by ticker:

- remote `buys` > cached `buys` → "+<delta×amount> TICKER" gain toast
  (delta capped at 9) and the cache updates
- a plan past `next_buy_epoch` with unchanged buys → slot marked overdue
  (amber ring); ≥1 overdue plan nudges the mood toward `waiting`, ≥2 toward
  `sad`, reverting when resolved
- after every successful poll the wall clock is re-synced via NTP

On connect the app becomes authoritative again: polls pause and the app may
resend `dca:count:` / `dca:plan:` plus any missed `dca:hit:` events. The
device never calls Titan or any signing API — the relay is read-only and the
URL/device id are compile-time `config.h` defines.

### Cloud state sync (provisioned devices)

Devices provisioned with a **device token** (3rd provisioning field) poll the
companion API for authoritative pet state while no app is connected:

```
GET https://api.finagotchi.app/device/state
Authorization: Bearer <deviceToken>

-> {"stage":4,"sub":4,"streak":7,"mood":"happy","points":120,"happy":80,"upd":1726000000}
```

- Poll cadence **60 s** (first poll ~20 s after boot); paused while the app
  is connected, like the DCA poll. If Wi-Fi dropped, the task silently
  rejoins with the stored credentials and retries next cycle.
- On HTTP 200 the fields are applied through the same code path as a BLE
  snapshot write (`stage` 1–12 maps to the base shapes per the table above,
  `sub` is optional and defaults to `stage`, `mood` is one of the mood names).
  Identical polls are skipped — no NVS writes when nothing changed. `item`
  is not part of the cloud snapshot and stays device-owned.
- On HTTP 401 the token is assumed bad: after **5 consecutive 401s** syncing
  stops until reboot (avoids hammering the API).
- The first successful apply sets the persisted `serverLinked` flag
  (`fina`/`srvlink` in NVS). While linked, the demo auto-evolve and the
  local day-based streak tick stay off — the server owns stage/streak.
  Only a device that has never been paired runs the demo.

### Gain toasts

`dca:hit:` (connected) and offline buy detection (standalone) spawn a gain
toast: "+n TICKER" centered on screen, floating up ~40 px with ease-out over
1.2 s, holding 0.6 s, then fading out over 0.7 s (LVGL alpha). Buy hits use
the app's reward amber (#F8B43C), poll-detected offline buys and status
messages the success green (#7ED6A7).


## On-screen stats row

The bottom of the pet screen shows a stats row: streak days, points
(k-suffix over 10k), and happiness as a small bar (the app's HappinessBar
pattern). Above it, a slim stage track fills light-blue toward the 12-stage cap
(PetCanvas stageTrack). Pet is scaled to R=88 and centered slightly above
middle to make room.

The day-based streak check is paused while connected (the app is
authoritative); it resumes on disconnect for offline mode.

## Waiting-for-sync scene

During the connectable pairing window with no app connected, the pet blends to
the `waiting` mood (0.45 s, like any `mood:` write) and the growth
dots along the top edge turn into a running light, with "Open the app to pair"
on the bottom line. On connect or pairing-window expiry both stop and the pet blends
back to its previous mood; on disconnect during an active window the scene
returns.

## Firmware rendering notes (what the device reproduces)

- Scene backdrop: two-zone sky/ground, tinted per the app's
  `BACKGROUND_COLORS` themes (exact rgba-over-#0B2858 composites), and the
  PetCanvas ground shadow — a dark ellipse under the creature that mirrors
  the idle float (tightens/fades as the pet lifts) and squashes with the
  reaction scale
- Radial bodies from `profiles.ts` (64 samples, same-angle morph lerp)
- Sphere-projected eyes from `face.ts` (`eyePoses` tangent basis, real 3D
  foreshortening, depth fade approximated by blending toward the body color)
- Seeded blink schedule (`createRng(0x5eed)`, incl. double blinks) and
  `loopNoise` liveliness — the device blinks in sync with the app
- Expressions override gaze/split/eyes, blended over 0.45 s
- Glow = body x1.15 at 22% (PetBody), eyes #f5f5f5 (PetEyes)
- Reactions as keyframe tracks; sparkle burst on stage-up (LevelUpAnimation)
- Idle float from PetCanvas (4 s loop)

While an app is connected, the on-device demo auto-evolve and the day-based
streak check are paused so the app has full control of the stage and stats.
On disconnect, gaze is cleared. The stage is saved (`fina`/`sub` in NVS), so it
survives a reboot, and once any app or server has set it the demo auto-evolve
never runs again. Once the device is
server-linked (successful cloud state sync), the demo auto-evolve and the
local streak tick stay off even while disconnected — the server is then
authoritative for stage/streak.

## Nearby radar (prototype)

Nearby discovery is separate from the authenticated phone GATT service. It
uses a short manufacturer-data payload in the BLE scan response; the existing
`Finagotchi` name and service UUID advertisement remain unchanged. Active
scanning is therefore required to receive the nearby payload.

Payload (13 bytes): two project-local marker bytes (`0xFF 0xFF`), ASCII `FG`,
protocol version `1`, a 24-bit device ID derived from the ESP32 MAC, stage,
mood, item, friendly action, and action sequence. `action=1` is a wave;
`action=0` means no active action. The marker is project-local and must be
replaced with an assigned company ID before a public production release.
MAC-derived IDs are a prototype convenience, not a long-term privacy design.

Peers expire after 15 seconds. RSSI is smoothed and mapped only to broad
near/mid/far rings: it does not provide direction or reliable distance, so the
radar never displays meters or coordinates. A wave is deduplicated by device
ID and sequence and produces a toast/dance on the receiving device.

Nearby packets are unauthenticated and can be spoofed. They carry no Wi-Fi
credentials, device tokens, DCA plans, points, or commands that change those
values. Provisioning, lock state, financial operations, and authoritative pet
updates remain on the existing MITM-secured GATT path.

`NEARBY_SIM=1` supplies three explicitly marked simulated peers for UI testing
without radio. `NEARBY_BLE=1` enables real scan-response advertising and
low-duty-cycle active scans, paused while the phone is connected or the display
sleeps. After the two-minute phone-pairing window, Nearby advertising switches
to scannable non-connectable packets rather than stopping.
