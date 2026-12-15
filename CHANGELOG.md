# Changelog

## 0.2.9

- **The phone's home screen now uses pages,** when there are too many apps for one screen, app overflow now goes to a next page. You can switch pages with L1 / R1 / dpad left/right on first/last icons of page.
- Installing, updating or uninstalling an app shows a popup at the top right with its icon
- Apps that change things in the game, like PedSwitcher, should respond faster
- The first time you open the phone in a game, our apps should come in with their own icons instead of plain ones. They still take a moment to show up
- Options can work as Start in apps that support it, instead of pausing GTA. [Digamma](https://github.com/Bentley734/Digamma) by Bentley734 should get it soon ([PR open](https://github.com/Bentley734/Digamma/pull/2))
- FruitBasket and app logs no longer fill up your drive, and the first start of 0.2.9 clears out old leftover files (sorry)
- In the store, uninstalling an app takes you back to the list, grayed-out buttons (like Unavailable, or Previous on a README's first page) can't be pressed, App audio and Dark Mode moved to Settings at the top right of the home tab, and FruitBasket audio no longer shows up as its own app

**For developers**

- Apps can show [GTA's own popups](docs/apps.md#the-games-own-toasts-and-help-text) with your app's icon, GTA's help text box, as well as [PS5 popups](docs/apps.md#notifications)
- Apps can open the [PS5 keyboard](docs/apps.md#text-input) over the game to let players type
- Apps can show a real list of up to 32 rows with icons and values, filled from C. See [Lists](docs/apps.md#lists)
- Apps can [save settings](docs/apps.md#settings) with a few lines of code
- Grayed-out buttons made with the SDK can't be pressed. See [Grayed-out buttons](docs/apps.md#elements)
- Live pages can interpret/pass through [Options button as proper input](docs/apps.md#options-as-start)
- Apps can read and write the game's memory from any thread without freezing the console, and say which game version they're made for. See [The game's memory](docs/apps.md#the-games-memory)
- Apps can call the game's natives without getting in each other's way, and look up game addresses that FruitBasket checks against your game version. See [Native calls](docs/apps.md#native-calls) and [Game addresses](docs/apps.md#game-addresses)
- Let FruitBasket put the jump at your hook site in the game's code, so two mods can't trip over the same site. See [Hook sites](docs/apps.md#hook-sites)
- Check which [SDK version](docs/apps.md#sdk-version) built an app in its log or `app.json`

## 0.2.8

- **Phone apps can play sounds through your TV and controller!** Sound should start after you restart the game once
- Gully Bird is the first app with sounds, update it to hear your flaps, points and crashes
- Set the TV and controller volume and the controller delay in FruitBasket's new App audio page (Credits & Settings)
- Works alongside FruityMusic, so your music keeps playing under app sounds
- For developers: play sounds from your app with a few lines of code. See [App audio](docs/apps.md#app-audio)

## 0.2.7

- **Apps in the store now have a README page!** Open it from an app's page to read its whole README
- App pages show a longer description and the app's release notes as What's New, with "more" to open long ones
- Fixed FruitBasket updates sometimes waiting until you opened another app
- For developers: the store page's text now comes from your README and release notes, no extra work. See [docs/store.md](docs/store.md)

## 0.2.6

- FruitBasket should now work alongside LeonidaLoader ([#10](https://github.com/hadobedo/FruitBasket/pull/10), thanks Bentley734)
- Fixed home screen icons for apps like PedSwitcher and Gully Bird sometimes not showing up
- App pages in FruitBasket scroll all the way back up to the icon and name again
- Less clutter under an app's name: just its version, size and where it's from

## 0.2.5

- **Home screen icons got a rework!** Any app can have its own now instead of just three, so PedSwitcher and Gully Bird finally show theirs (update them too)
- The store shows each app's author
- Fixed apps acting up after loading a save
- Apps that come with a payload say + PAYLOAD in the lists
- Fixed FruitBasket sometimes staying off for a whole game session when the game started (it happened with payloads that patch the game at boot, like fps unlocks)
- Apps can keep Circle for themselves on a page, so a game can use it as a button and leave with another combo ([#11](https://github.com/hadobedo/FruitBasket/pull/11), thanks Bentley734)
- Want your app in the store? PR it here or to [FruitBasket-repo](https://github.com/hadobedo/FruitBasket-repo)!

## 0.2.4

- **Phone apps can now show moving pictures at up to 30 frames a second**
- Apps can use DualSense buttons while their live page is open ([#9](https://github.com/hadobedo/FruitBasket/pull/9), thanks [Bentley734](https://github.com/Bentley734))
- Fixed some pages starting on a hidden button, so pressing Cross could do two things at once

## 0.2.3

- **Fixed saves failing to load with FruitBasket running.** Loading a save after opening the phone, or loading twice in a row, no longer closes the game ([#8](https://github.com/hadobedo/FruitBasket/issues/8), thanks [tepaseointenso](https://github.com/tepaseointenso) for tracking it down)
- Fixed FruitBasket apps missing from the phone for some characters or at some points in the story, and after loading a save
- Fixed phone apps sometimes only updating their screen every few seconds. Things that move in apps should now be smooth
- This update needs the game closed once
- Update FruityMusic and PedSwitcher too. Older versions won't start with this FruitBasket, and you should get a notification about it

## 0.2.2

- Installers now show a popup when they're done
- App installers can now include the payload the app needs, so apps like FruityMusic install from one file

## 0.2.1

- **FruitBasket updates no longer need a game restart!**
- Payloads that don't require a game restart can now update while you play, and should pick up where they left off. If one needs the game closed, you get a PS5 notification
- Fixed closing an app sometimes leaving the wrong pictures in the game ([#4](https://github.com/hadobedo/FruitBasket/pull/4), thanks [Bentley734](https://github.com/Bentley734))
- Fixed app pictures sometimes staying half-drawn
- App pages now show when an app loads and when it updates
- When an app is missing something it needs (like its payload), its "Needs" screen now only lists what's actually missing instead of everything
- New app releases on GitHub should now reach the store by themselves
- App makers can now release just one file, `install-<app>.elf`, for both the store and offline installs

## 0.2.0

### Added
- Live updates: phoned and apps update mid-game, payloads once the game closes. No reboot
- PS5 popup when an update needs the game closed
- "Needs FruitBasket 0.2.0" screen for apps on an older phoned
- Installed lists apps sent straight to the console (`make send`, test builds)
- Crash guard after 2 crashes in a row (`phoned/unguard` lifts it)
- SDK: `phone_page`, `phone_repeat`, stepper/slider rows
- SDK: `phone_code_alloc`, `phone_data_alloc`, `phone_code_write`, `phone_rodata_write` (+ `fb_*` versions)
- SDK: `PHONE_EV_GAME` / `phone_game_pid()` for game restarts
- SDK: native calls with the phone closed (NCREQ 4)
- SDK: credits logos

### Changed
- Limits raised: 96 events, 16 pages, 7 ints, 10 texts
- phoned's hooks moved out of the code padding VI-Patch uses
- Home screen card: full-width title, smaller buttons
- FruityFish radio renamed FruityMusic radio
- App icons cached, only re-fetched when they change
- Updating from 0.1 needs one game restart

### Fixed
- 0x8b crash on an updated app's screen
- Apps sharing a texture losing their pictures
- Crash when an app restarted as the phone opened
- "App area full" after many updates in one session
- Uninstalled app's tile opening another app
- Safer host memory copies, picture upload checks ([#1](https://github.com/hadobedo/FruitBasket/pull/1), [#2](https://github.com/hadobedo/FruitBasket/pull/2), thanks [Bentley734](https://github.com/Bentley734))

## 0.1

- First release
