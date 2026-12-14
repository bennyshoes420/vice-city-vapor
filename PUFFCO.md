# Puffco for GTA VI's phone — all-in-one PS5 payload

One ELF: **FruitBasket 0.2.9** (the GTA VI phone app host) with a **Puffco** app built in. The app drives your
Peak Pro over the **PS5's own Bluetooth chip**, with no dongle and no phone in between.

![screens](apps/puffco/screens.png)

## What you need

- A jailbroken PS5 with a payload loader
- GTA VI **01.002.001** (the build FruitBasket supports)
- A Puffco **Peak Pro**
- A Windows PC or Mac on the same network as the PS5 (any payload sender works too)

## Install (every boot)

1. **Unzip the download first.** Windows: right-click the zip, then **Extract All**. Mac: double-click the zip.
2. Boot the PS5 and start your ELF loader as usual.
3. On your computer, open the unzipped folder and double-click:
   - **Windows:** `Send to PS5 - Windows.bat`
   - **Mac:** `Send to PS5 - Mac.command`

   Type the PS5's IP address when asked, and press Enter. You can find it on the PS5 under Settings > Network >
   Connection Status > View Connection Status. The IP is remembered, so next time you just press Enter.
4. Wait for the PS5 notification **"FruitBasket is ready"**.
5. Start GTA VI and open the phone. **Puffco** is on the home screen, next to FruitBasket.
   If it's missing, close and reopen the phone a couple of times.

Send it **before** starting the game, once per boot (like FruitBasket). The Puffco app is installed into
`/data/fruitbasket/apps/puffco/` and started by FruitBasket from then on.

**The first time you double-click it**, your computer may block a file from the internet:
- **Windows** shows "Windows protected your PC": click **More info**, then **Run anyway**.
- **Mac** says it can't verify the file: open **System Settings > Privacy & Security**, scroll down, and click
  **Open Anyway** next to "Send to PS5 - Mac". (On older macOS: right-click the file, then **Open**.)

Keep the files together in one folder: `Send to PS5 - Windows.bat` runs `send-to-ps5.ps1` next to it.
`send.py` does the same job from a terminal, if you have Python.

**Already run FruitBasket from its store?** Then you can skip the AIO and send `extras/install-puffco.elf` once
instead. It installs just the app.

## First pairing (once)

1. Put the Peak Pro in pairing mode: **hold its button about 6 seconds, until it pulses blue.**
2. In the phone: **Puffco → Scan & connect**. The Status row walks through
   *Scanning → Connecting → Pairing → Opening Lorax → Unlocking → Connected*.

The PS5 then stores the Puffco's key. From then on the app **reconnects by itself** every time it starts, and
whenever the Puffco comes back in range. No pairing mode needed.

## Using it

| Tab | What's there |
|---|---|
| **Puffco** | Status, what the Puffco is doing (Ready / Heating up / Ready to dab / Finishing), temperature, time left. **Start heat cycle, Boost, Stop, Scan & connect** |
| **Device** | Name, battery (with charging), target temperature, current profile (name, °F, time) |
| **Profiles** | The selected profile; switch to profile 1–4 |
| **Settings** | Stealth mode, brighter / dimmer, lantern; Disconnect, Forget this Puffco, Power off |

- Controls are grayed out while it isn't connected.
- **Power off** asks for a second press within 3 seconds.
- **Time left** is an estimate. The Peak Pro doesn't report it, so the app counts down the profile's time from when
  the cycle reaches "Ready to dab".
- Temperatures come from the device in °C and are shown in °F.

## If something's off

| Status | Meaning / fix |
|---|---|
| *No Bluetooth access (see the log)* | The app couldn't open the PS5's Bluetooth controller. Check the log (below) |
| *No Puffco found. Wake it, then retry* | Press its button so it's awake (pairing mode for the first time), then Scan & connect |
| *Pairing needed: hold the button till it pulses blue* | The Puffco wants a pairing: pairing mode, then Scan & connect |
| *Couldn't connect to the Puffco* | Out of range or asleep. If it was paired before, the app retries every 15 s |
| *Not a Peak Pro? (no Lorax service)* | It connected to something that isn't a Peak Pro. Use **Forget this Puffco** and scan again |
| *The Puffco refused the unlock* | Older Puffco firmware may use another unlock key; send the log |

**Logs** (over FTP): `/data/fruitbasket/apps/puffco/puffco.log` (the app) and
`/data/fruitbasket/phoned/phoned.log` (FruitBasket). Every Bluetooth step is logged with its result.

**Don't run another PS5 Bluetooth payload at the same time** (GhostTooth, HearBridge, BlueV...). Only one payload
can drive the controller the app uses.

## How it works

```
GTA VI phone ── FruitBasket (phoned) ──UDP── Puffco app ──USB──► PS5 Bluetooth chip, controller 0 ──BLE──► Peak Pro
                                              app.c          ble/hci_usb.c  hci.c  smp.c  gatt.c   lorax/lorax.c
```

- **Bluetooth:** the PS5's wireless chip is one USB device (`/dev/ugen0.2`) with two controllers. Controller 1
  is the DualSense and is **never touched**. The app talks raw HCI to controller 0 (events `0x82`, ACL `0x81`/`0x01`,
  commands on the control pipe), the layout GhostTooth documented. Following GhostTooth's rules, it never sends
  HCI Reset and never detaches the kernel driver, which keeps polling the same pipes and takes some packets. To
  cope, the app keeps 48 event and 16 ACL reads queued and retries every step, and it checks the USB descriptor
  shows exactly that two-controller chip before sending anything.
- **Pairing:** LE legacy "Just Works" with bonding. The long-term key is kept in the app's settings, so
  reconnects only re-encrypt.
- **Puffco control:** the Lorax protocol, with the unlock, paths and units taken from
  [PuffcoBLE](https://github.com/Fr0st3h/PuffcoBLE)'s working client.

## Testing: what's verified and what isn't

**Verified here:**
- Everything compiles for the PS5 with the official payload SDK, warning-free. The AIO rebuilds byte-for-byte from
  the included source with `make aio`.
- The whole Bluetooth stack ran on a PC against a **simulated PS5 controller + Peak Pro**: first pairing,
  reconnect with the stored key, every control, a lost connection event, a stale link from an earlier run, the
  Puffco forgetting the pairing, a Puffco not in pairing mode, power-off. Under **20% packet theft** it connected
  40/40 times and every poll and command went through. At 35% theft it still connected 33/40 times.
- AES-128 and the pairing math match the FIPS-197 and Bluetooth Core spec test vectors.
- FruitBasket's install of the bundled app (first run, repair, leaving a newer store version alone) was tested.
- The screens were rendered with FruitBasket's own preview tool (`screens.png`).

**Not verified, because I have no PS5 or Peak Pro.** Your first run is the real test. The likeliest points of
failure, in order:
1. **The PS5 kernel letting the app's USB transfers through** to controller 0 next to its own driver. GhostTooth
   shows it's possible, but its code is closed, so the exact method may differ. If so, the log shows a
   `[usb] USB_FS_...` error and the status *No Bluetooth access*.
2. **The Peak Pro accepting legacy pairing.** If it insists on LE Secure Connections, the log shows
   `[smp] the device failed the pairing: authentication requirements`.
3. **Heater temperature / target paths** (`/p/app/htr/temp`, `/p/app/htr/tcmd`) come from magikh0e's project, not
   PuffcoBLE. If they're wrong, those rows show `--` and everything else still works.
4. How much traffic the kernel really takes. If it's a lot, the first pairing may finish without keeping the key,
   and the next connection would pair again.

If any of that happens, `puffco.log` has what's needed to fix it.

## Build from source

`source/FruitBasket-with-Puffco-src.tar.gz` is the full tree: FruitBasket (upstream commit `a48290e`) plus the
Puffco app and the small all-in-one change, also as `source/fruitbasket-aio.patch`. You need the
[PS5 payload SDK](https://github.com/ps5-payload-dev/sdk), clang/lld 18, nasm, and Python 3 with numpy and Pillow.

```
make aio                      # release/FruitBasket-AIO.elf
make -C apps/puffco test      # the Bluetooth stack against the simulator, on a PC
make -C apps/puffco release   # apps/puffco/build/install-puffco.elf
```

## Files

| File | |
|---|---|
| `FruitBasket-Puffco-AIO.elf` | **Send this.** FruitBasket + Puffco |
| `extras/install-puffco.elf` | Only the Puffco app, for an existing FruitBasket |
| `extras/puffco.elf` | Runs the app once without installing it (testing) |
| `Send to PS5 - Windows.bat` | Double-click on Windows to send the AIO (uses `send-to-ps5.ps1`) |
| `Send to PS5 - Mac.command` | Double-click on a Mac to send the AIO |
| `send.py` | The same from a terminal, with Python: `python3 send.py <PS5-IP> FruitBasket-Puffco-AIO.elf` |
| `source/` | Full source (GPLv3, as FruitBasket) and the patch |

SHA-256 of `FruitBasket-Puffco-AIO.elf`: `bc9339817c56cca6ecdf51ddda848a39b4bff5bd55e78010416f6bb0deae272e`

FruitBasket is by hadobedo / Nicks_Works (GPLv3). Lorax protocol details are from PuffcoBLE (Fr0st3h) and
puffco-peak-control (magikh0e). PS5 Bluetooth layout is from GhostTooth's published notes. Not affiliated with
Puffco, Sony or Rockstar.
