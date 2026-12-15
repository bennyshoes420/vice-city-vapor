# Puffco for GTA VI's phone (PS5)

Control a **Puffco Peak Pro** from the iFruit phone in GTA VI on a jailbroken PS5, over the PS5's own Bluetooth.
No dongle, no phone in between.

This is a fork of **[FruitBasket](https://github.com/hadobedo/FruitBasket)** by hadobedo / Nicks_Works, the package
manager and app SDK for the GTA VI phone. All the phone, hooking and app-hosting work is theirs. This repository adds
one app, `apps/puffco`, and an all-in-one build that bundles it into FruitBasket's `phoned`.

![screens](apps/puffco/screens.png)

## Status

v1.0.1 is tested on a real PS5 (GTA VI 01.002.001, FruitBasket 0.2.9) with a Peak Pro: scan, pair and control all
work.

## Install

1. Download `FruitBasket-Puffco-AIO.elf` from [Releases](../../releases/latest).
2. After jailbreaking, send it with the payload loader you normally use, before starting the game. Wait for
   "FruitBasket is ready".
3. Turn off Bluetooth on your phone (or disconnect any Puffco app), so the Puffco advertises.
4. Hold the Puffco's button until it pulses blue. In GTA VI open the phone, then **Puffco > Scan & connect**.

After the first pairing it reconnects by itself.
Full details, the Bluetooth design and troubleshooting are in [PUFFCO.md](PUFFCO.md). FruitBasket's own README is
kept as [FRUITBASKET.md](FRUITBASKET.md).

Logs: `/data/fruitbasket/apps/puffco/puffco.log` and `/data/fruitbasket/apps/puffco/bt.log` (every Bluetooth step and
every device each scan heard).

## Build

Needs the [PS5 payload SDK](https://github.com/ps5-payload-dev/sdk), clang/lld 18, nasm and Python 3 with numpy
and Pillow.

```
make aio                     # release/FruitBasket-AIO.elf: FruitBasket + Puffco in one ELF
make -C apps/puffco release  # apps/puffco/build/install-puffco.elf
make -C apps/puffco test     # the Bluetooth stack against a simulated controller and Peak Pro, on a PC
```

## Credits

- **FruitBasket** and its SDK: [hadobedo / Nicks_Works](https://github.com/hadobedo/FruitBasket), GPLv3.
  If you like this, [support them on Ko-fi](https://ko-fi.com/nicksworks).
- **Puffco Lorax protocol** details: [PuffcoBLE](https://github.com/Fr0st3h/PuffcoBLE) by Fr0st3h, and
  puffco-peak-control by magikh0e.
- **PS5 Bluetooth controller layout**: GhostTooth's published notes.
- **PS5 payload SDK**: [ps5-payload-dev/sdk](https://github.com/ps5-payload-dev/sdk).

Not affiliated with Puffco, Rockstar Games, Take-Two or Sony.

## License

GPLv3, the same as FruitBasket. See [LICENSE](LICENSE).

Changes from FruitBasket 0.2.9 (December 2026): added `apps/puffco`; added the bundled-app support used by `make aio`
(`sdk/runtime/host.c` under `FB_BUNDLE`, `sdk/tools/bundle.py`, and the `aio` targets in `Makefile` and
`sdk/Makefile`); moved FruitBasket's README to `FRUITBASKET.md`.
