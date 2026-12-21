# Vice City Vapor: Puffco for GTA VI's phone

Control your **Puffco Peak Pro** from the iFruit phone in GTA VI on a jailbroken PS5, over the PS5's own Bluetooth.
No dongle and no phone in between.

## Description

Pair your Peak Pro once, then use the in-game phone like the Puffco app. Home shows your Peak Pro lit in the heat
profile's colour, with your profile, battery, bowl temperature and total dabs. Press Start and it turns into an animated
heat screen: an arc that grows as the chamber heats, smoke pouring off it, a countdown while the cycle runs,
and DONE at the end. Edit your four profiles (temperature, duration, vapor control, colour on a colour wheel), set the
lantern's colour and animation, brightness and stealth mode, and see your dabs a day. Reconnects by itself after the
first pairing, and stays connected until you disconnect.

![the heat screen](preview.gif)

![screens](screens.png)

What's new: [CHANGELOG.md](CHANGELOG.md)

## Install

**From the FruitBasket store** (FruitBasket 0.3.1 or newer, GTA VI 01.002.001 on a jailbroken PS5): open FruitBasket on
the phone and install **Vice City Vapor**. Or send `install-vice-city-vapor.elf` from [Releases](../../releases/latest)
to your payload loader while FruitBasket runs. Updates come through the store.

After installing a new version, close GTA VI fully and open it again: the game keeps the phone screen it first loaded.

The all-in-one `Vice-City-Vapor-AIO.elf` (1.0.2) is retired: it carried its own copy of FruitBasket's phone host, which
clashed with FruitBasket as soon as FruitBasket updated. If you used it, take it out of your payload loader.

## First pairing

1. Turn off Bluetooth on your phone (or close the Puffco app), so nothing else holds the Puffco.
2. Hold the Puffco's button until it pulses blue (pairing mode).
3. In GTA VI open the phone, then **Vice City Vapor > Pair new Puffco**.

After that, **Connect** (or the app by itself) reconnects. To pair it again from scratch, Forget it on **Paired
Puffcos** and repeat the steps.

**Other Bluetooth apps.** Only one program can drive the PS5's Bluetooth chip at a time. From 1.0.4 Vice City Vapor
takes turns with FruitBasket apps that do the same (FruitBasket 0.3.7's `phone_claim("bluetooth")`): while it's
connected, they say it has the chip, and while one of them has it, Connect says which. Disconnect in one app before
connecting in the other. Payloads outside FruitBasket (GhostTooth, HearBridge, BlueV...) don't take turns, so don't run
them at the same time.

## Tabs

- **Home:** your Peak Pro (the heat screen while it heats), its name and state, the selected profile with Start,
  Battery (dabs left), Bowl Temp (safe to touch or hot), Total Device Dabs. Boost, Stop heating, then Status,
  Connect, Pair new Puffco, Disconnect, Paired Puffcos, Power off; About at the bottom
- **Profiles:** your 4 profiles in their own colors. Open one to use it, rename it, or change its temperature,
  duration, vapor control (Smooth, Bold, Intense, Extreme) and color, then Save it to the Puffco
- **Lighting:** lantern on / off, its color and animation (Static, Breathing, Rising, Circling), brightness, stealth mode
- **Metrics:** total dabs, the Puffco's average a day, dabs a day for the last 14 days, today, current and best streak.
  Counted on the PS5 from the days the app sees your Puffco (the Puffco app's own metrics live in its cloud)
- **Paired Puffcos** (from Home): the Puffcos paired with this PS5, Forget on each (press twice) and Forget all.
  Forget removes only the PS5's pairing; the Puffco keeps its settings
- **Color** (from a profile's or the lantern's Color row): a colour wheel. Left / Right on Hue and Brightness, or pick a
  preset, then Save

## Troubleshooting

Logs are in `/data/fruitbasket/apps/puffco/`: `puffco.log` (what the app did) and `bt.log` (every Bluetooth step,
and every device each scan heard); `/data/fruitbasket/phoned/phoned.log` for the phone host. Each starts with the
version and build time. "No paired Puffco nearby" means Connect found none it knows: use Pair new Puffco. If the
Puffco isn't found at all, something else (a phone) is probably connected to it.

If it keeps dropping, move the Puffco closer to the PS5 (about 1 m), and keep your phone's Bluetooth off. From across the room the signal is weak and the
link drops every 15-30 s; up close it held. Don't put an already paired Puffco into pairing mode while connected.

Renamed Puffcos are found by their Puffco Bluetooth service and address, whatever the name. If yours still isn't
found, put its name (or part of it) on a line in `/data/fruitbasket/apps/puffco/name.txt`.

## How it works

The PS5's wireless chip is one USB device with two controllers. Controller 1 is the DualSense and is never touched.
The app talks raw HCI to controller 0 (`ble/`), pairs with LE "Just Works" bonding and keeps the key, then speaks
Puffco's Lorax protocol (`lorax/`). It never sends HCI Reset or detaches the kernel driver, and it retries every step
because the system's driver takes some packets.

The heat screen (`dial.c`) is drawn in C into a 256 x 256 picture, encoded as BC7 and sent to FruitBasket's live page
20 times a second while it heats (2 otherwise), only while Home is on screen, and pauses briefly after each press. Its colour is the profile's lamp colour, read from the
Puffco (`/p/app/thc/colr`). The idle Peak Pro is `art/peak.py`'s drawing, lit by `dial.c`. The colour wheel and the
Metrics chart are drawn the same way into four 128 x 128 pictures.

## Build

Needs the [PS5 payload SDK](https://github.com/ps5-payload-dev/sdk), clang/lld, nasm and Python 3 with numpy and
Pillow. The app builds inside a FruitBasket checkout:

```
git clone https://github.com/hadobedo/FruitBasket
git clone https://github.com/bennyshoes420/vice-city-vapor FruitBasket/apps/puffco
cd FruitBasket/apps/puffco
make vcv          # build/install-vice-city-vapor.elf: the release, FruitBasket's store installer
make aio          # build/Vice-City-Vapor-AIO.elf: the retired all-in-one (bundles FruitBasket 0.3.0's host)
make bt-test      # the Bluetooth stack against a simulated PS5 controller and Peak Pro, on a PC
make check        # FruitBasket's pre-release checks
make dial-preview # the heat screen's frames on a PC (build/dial-frames.raw)
```

## Credits

- **[FruitBasket](https://github.com/hadobedo/FruitBasket)** and its SDK by hadobedo / Nicks_Works (GPLv3).
  Everything that puts apps on the GTA VI phone is theirs.
  [Support them on Ko-fi](https://ko-fi.com/nicksworks).
- **puffsn0w** by SoyMilkIsOk: its Bluetooth code ([puff-studio](https://github.com/SoyMilkIsOk/puff-studio),
  `puffco-ble.js`, MIT) showed the battery, heat-cycle and profile paths, and
  [puffco-py](https://github.com/SoyMilkIsOk/puffco-py) by SoyMilkIsOk the Puffco Bluetooth address ranges used to find
  renamed Puffcos.
- **Vapor control** values and profile paths: [desk_Puff](https://github.com/WeedenAndrew/desk_Puff) by WeedenAndrew
  (its capture notes) and [PuffcoMonitor-ForPc](https://github.com/RamenNuudlss/PuffcoMonitor-ForPc) by RamenNuudlss.
- **Lorax protocol** details: [PuffcoBLE](https://github.com/Fr0st3h/PuffcoBLE) by Fr0st3h and puffco-peak-control by
  magikh0e.
- **PS5 Bluetooth controller layout:** GhostTooth's published notes.
- **Look:** modelled on Puffco's own app (layout, heat screen, colour wheel). The Peak Pro drawing and all code here
  are original.

Not affiliated with Puffco, Rockstar Games, Take-Two or Sony.

## License

GPLv3, the same as FruitBasket, whose SDK this app is built with. See [LICENSE](LICENSE) and [NOTICE](NOTICE).

Vice City Vapor's own code is Copyright (C) 2026 bennyshoes420. If you use any of it in your app, fork or rewrite, you
must credit it, as [NOTICE](NOTICE) says (an additional term under GPLv3 section 7(b)).
