# Changelog

Versions follow the repo's commits: one squashed commit per release (2nd commit = v1.0.2).

## v1.0.4 (2026-12-20)

Takes turns with other Bluetooth apps. Built with the FruitBasket 0.3.7 SDK; still runs on FruitBasket 0.3.1 or newer.

### Bluetooth turn-taking
- Vice City Vapor claims the PS5's Bluetooth chip (`phone_claim("bluetooth")`, new in FruitBasket 0.3.7) before it
  opens it, and gives it back when it lets the Puffco go: Disconnect, Forget, Power off, or a Connect that found
  nothing and won't retry. Through a dropped link and its reconnects it keeps the chip, and closing the app or the game
  lets it go by itself.
- If another app that takes turns (FruitDabs, say) has the chip, Connect doesn't touch it and says
  "Bluetooth in use by FruitDabs: disconnect it there". Disconnect there, then Connect here.

### Credit
- New `NOTICE`: Vice City Vapor's code is Copyright (C) 2026 bennyshoes420, and under GPLv3 section 7(b) anything
  built from it must credit "Vice City Vapor by bennyshoes420" in its README and About page.
- Code comments no longer name the people or Puffcos it was tested with.

## v1.0.3 (2026-12-16)

In the FruitBasket store. One download: `install-vice-city-vapor.elf`, built with the FruitBasket 0.3.1 SDK, runs on
FruitBasket's own phone host. The all-in-one ELF bundled its own copy of that host, which clashed with FruitBasket as
soon as FruitBasket updated (issue #3), so it is retired.

### Fixes
- Profiles no longer stay on "Reading...": on the slower Bluetooth link a status poll could take over a second, and the
  next poll then always went first. Each poll is now followed by one profile read, and a failed read is tried again.
- Pressing Pair new Puffco (or Connect) again while one is running no longer queues a second pairing that broke the
  link just made.
- Pair new Puffco waits a few seconds for a Puffco that shows pairing mode before trying one that doesn't.

## v1.0.2 (2026-12-16)

One download: `Vice-City-Vapor-AIO.elf`. The FruitBasket add-on (`install-vice-city-vapor.elf`) isn't part of this
release: in testing it couldn't hold a steady Bluetooth link yet.

### Vice City Vapor
- The app is called **Vice City Vapor** on the phone (home icon, title, About). Its id stays `puffco`. The repo is now
  `bennyshoes420/vice-city-vapor` (the old `puffco-ps5` link redirects).
- One ELF, no FruitBasket install: `Vice-City-Vapor-AIO.elf` has FruitBasket's phone host built in with only this app.
  It leaves out the FruitBasket store app and FruitBasket's audio payload, and never hands over to a FruitBasket host
  installed on the same PS5 (FruitBasket 0.3.1's took over from it and the PS5 crashed when the game started). Its PS5 popups say Vice City Vapor and show
  the version and build time ("Vice City Vapor 1.0.2 is ready - launch the game (built ...)"), and so do the logs.

### Laid out like the Puffco app
- Tabs: **Home, Profiles, Lighting, Metrics**, plus a **Color** page and a **Paired Puffcos** page.
- **Home:** the Peak Pro lit in the heat profile's colour; its name and state (READY TO RIP...); the selected profile
  with Start; Battery with dabs left; Bowl Temp (Safe to touch / Hot); Total Device Dabs; Boost and Stop heating; then
  Connection: Status, Connect, Pair new Puffco, Disconnect, Paired Puffcos, Power off. About is a row at the bottom
  with the version and build time.
- **Animated heat screen** on Home while heating: a ring in the profile's colour (any colour, read from the Puffco), an
  arc that grows as the chamber heats with smoke off its head, a countdown, DONE at the end.
- **Profiles:** the 4 profiles in their own colours, and an editor for each: use it, name, temperature (400-644 °F),
  duration (0:05-3:00), vapor control (Smooth, Bold, Intense, Extreme), colour, Save. Works with FruitBasket's lists
  off too (plain rows you can pick).
- **Color page:** a colour wheel like the Puffco app's; Hue and Brightness on D-pad Left / Right, presets, Save / Cancel.
- **Lighting:** lantern on / off, colour and animation, brightness, stealth mode.
- **Metrics:** total dabs, the Puffco's dabs a day, a 14-day chart, today, current and best streak (counted on the PS5).

### Connecting
- **Pair new Puffco** (Home): put the Puffco in pairing mode (hold its button till it pulses blue), then press it. It
  goes for the Puffco that advertises pairing mode. **Connect** only reconnects to Puffcos already paired with this PS5;
  it never pairs one by itself.
- **Paired Puffcos** page: every Puffco paired with this PS5 (up to 4), the connected one marked, Forget on each (press
  twice) and Forget all. Forget removes only this PS5's pairing: the Puffco keeps its profiles and settings. Using it
  again takes pairing mode and Pair new Puffco.
- Stays connected: the link runs at 30-50 ms with a 6 s timeout (as 1.0.1) and turns down a Peak Pro's request for
  15 ms. At 15 ms the PS5's Bluetooth chip, which it shares with the DualSense, lost the link every few seconds.
  It always answers the Puffco's request (left unanswered, a Peak Pro dropped the link every 30 s).
- After a drop it reconnects by itself, keeping the pairing. A link that drops while it's being set up is tried again
  at once instead of showing "Couldn't connect". A saved key that the Puffco refuses twice is replaced by a fresh
  pairing; a lost link never counts against the key.
- If the Puffco stops answering while the app still shows Connected (seen after it was put into pairing mode), the app
  drops that link after 3 timeouts in a row and reconnects.
- Bluetooth reads that failed to be queued again are put back, so the PS5's own Bluetooth stack can't slowly take all
  the Puffco's replies.
- Keep the Puffco close to the PS5 (about 1 m worked best in testing): from across the room the signal was weak and
  the link dropped every 15-30 s.
- Puffcos with a custom name are found (Puffco's Bluetooth company id 0x0c03, service and address ranges).
- Pairing trades identity keys both ways, as phones do.

### Fixes
- Buttons answer faster: a press goes before the Bluetooth poll and before the heat screen's next frame, and the phone
  shows it at once (Starting..., Stopping...). The heat screen runs at 20 fps while heating and 2 fps otherwise.
- The Puffco no longer heats by itself while you move through the menus (the game sent Home's Start along with other
  presses).
- Profile colours read on newer Peak Pro firmware (8 raw bytes).
- Scrolling back up works on every page.
- No more "Needs FruitBasket 0.2.9" screen when FruitBasket turns its lists off for a game session.
- Battery showed ~3000%: now reads the state of charge.
- New app icon: a Peak Pro drawing. README credits puffsn0w, puffco-py, desk_Puff, PuffcoMonitor-ForPc, PuffcoBLE
  and GhostTooth.

## v1.0.1 (2026-12-15)
- First working release: pair a Peak Pro over the PS5's own Bluetooth, start / boost / stop heat cycles, battery,
  profiles, stealth, brightness, lantern. Shipped as an all-in-one ELF with FruitBasket 0.2.9.
- Scan fix: the Peak Pro wasn't heard in 1.0.0's scan.
