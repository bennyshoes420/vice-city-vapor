# Changelog

Versions follow the repo's commits: one squashed commit per release (2nd commit = v1.0.2).

## v1.0.2 (unreleased)

### Vice City Vapor
- The app is called **Vice City Vapor** on the phone (its home icon, title and About). Its id stays `puffco`, so
  settings, the pairing and store installs carry over. The repo is now `bennyshoes420/vice-city-vapor` (the old
  `puffco-ps5` link redirects). The release ELFs are `Vice-City-Vapor-AIO.elf` and `install-vice-city-vapor.elf`.

### Laid out like the Puffco app
- Tabs are now **Home, Profiles, Lighting, Metrics** (was Puffco, Device, Profiles, Settings), plus a **Color** page.
- **Home:** the Peak Pro, lit in the heat profile's colour while idle; its name and a state pill (READY TO RIP...);
  the selected profile's card with Start; Battery with dabs left; Bowl Temp (Safe to touch / Hot); Total Device Dabs.
  Boost, Stop heating and the connection rows (Status, Scan & connect, Disconnect, Forget, Power off) at the bottom.
- **Animated heat screen** on Home while heating, at up to 30 fps: a ring in the profile's colour, an arc that grows as
  the chamber heats with smoke off its head, a countdown, DONE at the end. The colour is read from the Puffco
  (`/p/app/thc/colr`), any colour.
- **Profiles:** the 4 saved profiles in their colours, and an editor for each: use it, name (PS5 keyboard),
  temperature (400-644 °F), duration (0:05-3:00), vapor control (Smooth, Bold, Intense, Extreme), colour, Save.
- **Color page:** a colour wheel like the Puffco app's; Hue and Brightness on D-pad Left / Right, presets (White among
  them), Save / Cancel. For a profile's colour and the lantern's.
- **Lighting:** lantern on / off, lantern colour and animation (Static, Breathing, Rising, Circling, Circling slow),
  brightness (10% steps), stealth mode.
- **Metrics:** total dabs, the Puffco's own dabs a day, a 14-day chart, today, current and best streak. Counted on the
  PS5 from the days the app sees the Puffco (the Puffco app's history is in its cloud).

### Puffco only, no FruitBasket
- New `Vice-City-Vapor-AIO.elf` (`make aio`): one ELF to send, no FruitBasket install. It has FruitBasket's phone host built in
  with the Puffco app and leaves the FruitBasket app out, so only Puffco shows on the phone. `install-vice-city-vapor.elf`
  stays for people who use FruitBasket. Its console popups say **Vice City Vapor** ("Vice City Vapor is ready - launch
  the game").

### Fixes and other changes
- Two or more Puffcos: the app remembers every Puffco it paired (up to 4). Forget only stops reconnecting; scanning
  again for a Puffco it knows reuses that Puffco's key, because a Peak Pro that still holds a pairing refuses a new
  one ("pairing not supported") and then never answers the unlock. When that happens with a Puffco the app doesn't
  know, it now says to hold the button till it pulses blue (pairing mode), not "refused the unlock".
- Some Peak Pros dropped the link about 30 s after every connect ("unacceptable connection parameters"): the app now
  answers the Puffco's request for other connection parameters and applies them.
- Puffcos with a custom name are found: the scan also knows Puffco's Bluetooth company id (0x0c03) in the advert.
- The connection status has its own row, so a long one no longer runs over the "Status" title.
- Buttons answer faster: a press stops the Bluetooth status poll so its command goes first (presses waited up to 12 s
  behind a full read), and the phone shows it at once (Starting..., Stopping..., Selecting the profile...).
- The Puffco no longer heats by itself while you move through the menus: the game sent Home's Start along with other
  presses (list rows, Stop, Disconnect). Start now waits a moment and is dropped when another press comes with it, and
  only counts on Home.
- Profile colours read on newer Peak Pro firmware, which keeps them as 8 raw bytes: the Color page no longer says it
  couldn't read the colour, and the dots on Profiles and Home show each profile's colour.
- Scrolling back up works on every page: the heat screen, Start, the Metrics cards and the Lighting and Color
  steppers each sit in their own navigation column (the game skipped a lone button between groups, so Up never reached
  it). About left the top bar and is a row at the bottom of Home; it shows the version and when that build was made.
- Puffco no longer stops at a "Needs FruitBasket 0.2.9" screen when FruitBasket has its lists off for a game session
  (seen with `Vice-City-Vapor-AIO.elf`). The Profiles list is optional now: without it, Profiles shows the 4 profiles as plain
  rows you can pick, and the rest of the app works as usual.
- Battery showed ~3000%: now reads the state of charge (`/p/bat/soc`).
- Renamed Puffcos connect: found by the Lorax service, Puffco's Bluetooth address ranges, or peak / puffco / proxy /
  pivot in the name; `name.txt` adds more names.
- Heater target falls back to `/p/app/htr/ttag` where `/p/app/htr/tcmd` is missing.
- New app icon: a Peak Pro drawing.
- README credits puffsn0w, puffco-py, desk_Puff, PuffcoMonitor-ForPc, PuffcoBLE and GhostTooth.
- The repo holds just the app: builds inside a FruitBasket 0.3.0 checkout and ships as `install-vice-city-vapor.elf`
  (FruitBasket store or a one-time send), plus `Vice-City-Vapor-AIO.elf` for no FruitBasket. Needs FruitBasket 0.2.9 or newer.

- Fewer drops: the link now waits 6 s (was 2 s) without hearing the Puffco before it counts as lost, at the
  interval the Puffco asks for. Drops were "supervision timeout" while the controller and the Puffco were busy.
- A drop in the middle of reconnecting no longer throws away the pairing ("the stored key was refused" was really
  the link already gone), and after a drop the app retries every few seconds by itself instead of stopping at
  "Couldn't connect to the Puffco".
- Pairing now trades identities both ways, like a phone does: we send ours and take the Puffco's. Untested guess
  for the Peak Pro staying in its blue pairing pulse after connecting.
- With several Puffcos around, the scan no longer grabs the first one it hears: it listens 2 s more, tries one paired
  before first, then the strongest signal, and moves on to the next if one turns it away (not in pairing mode).
- A saved key that fails twice in a row is set aside and the Puffco is paired fresh (the old key stays saved until the
  new pairing works), so a Puffco that dropped its pairing no longer loops on "Couldn't connect to the Puffco".
- The version and build time show when the payload starts: on the PS5's "is ready" popup, printed to the payload
  loader's output, at the top of phoned.log, puffco.log and bt.log.
- Forget really forgets now: it removes that Puffco's pairing from this PS5 completely (before, a backup copy of the
  key let it reconnect without pairing mode). Nothing on the Puffco changes: its profiles and settings stay, and so do
  the app's other settings. Connecting it again needs its pairing mode.
- New **Paired Puffcos** page (Home > Connection): every Puffco paired with this PS5, the connected one marked, with
  Forget on each (press twice) and Forget all. It replaces Home's "Forget this Puffco" row.
- The link gets exactly the connection parameters the Puffco asks for, and no update when it already has them. (A
  longer timeout in test12 made the Peak Pro ask again and again, and each change was another chance to drop.)
- A Puffco that turned the app away this run (not in pairing mode) is tried last, so it no longer costs ~6 s on every
  connect.
- Presses come first: the heat screen sends no frame for 0.4 s after a press, and runs at 20 fps while heating and
  2 fps otherwise (it was 30 fps all the time; presses took 1.4-2.4 s to answer).
- The all-in-one no longer installs or starts FruitBasket's app audio payload (the Puffco app makes no sound).
- Connect only reconnects to a Puffco already paired with this PS5. A new (or forgotten) Puffco is paired only from
  the new **Pair new Puffco** row, after putting it in pairing mode: a Peak Pro accepts a new pairing even outside
  pairing mode, so Connect used to pair a forgotten Puffco again by itself.
- Pair new Puffco goes for a Puffco that advertises pairing mode (a Peak Pro's advert data reads 02 02 .. then), and
  only falls back to the others when none does. The scan logs each Puffco's advert data.
- Connects at the parameters a Peak Pro asks for (15 ms, 2 s timeout) from the start, so the link never has to change
  them: after each change the link dropped about 10 s later (PS5 logs, 2026-12-16).
- On start, a few quick tries to reconnect the paired Puffco (the first one often failed to set up).

## v1.0.1 (2026-12-15)
- First working release: pair a Peak Pro over the PS5's own Bluetooth, start / boost / stop heat cycles, battery,
  profiles, stealth, brightness, lantern. Shipped as an all-in-one ELF with FruitBasket 0.2.9.
- Scan fix: the Peak Pro wasn't heard in 1.0.0's scan.
