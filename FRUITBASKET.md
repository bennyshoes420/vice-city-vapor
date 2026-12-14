<p align="center">
  <img src="docs/readme/banner.jpg" alt="FruitBasket + FruitBasket SDK: the Home and Apps pages on the iFruit phone in GTA VI" width="100%">
</p>

[![Ko-fi](https://img.shields.io/badge/Ko--fi-support%20me-FF5E5B?logo=ko-fi&logoColor=white)](https://ko-fi.com/nicksworks)

**A package manager for the iFruit phone in GTA VI.** Think Cydia, but on your in-game phone.

Install, update and remove apps and payloads from the phone. Needs a jailbroken PS5.

## Install

1. Send `FruitBasket.elf` from [Releases](../../releases/latest) before starting the game. You'll get a "FruitBasket is ready" notification.
2. Start GTA VI (01.002.001) and open the phone. FruitBasket should appear on the home screen!
3. Not there? Close and reopen the phone a few times. Still missing? [Open an issue](../../issues/new) with `/data/fruitbasket/phoned/phoned.log` (FTP).

Browse apps in the Apps tab. Updates, FruitBasket's own included, show up in Installed.

Using LeonidaLoader? If GTA VI won't start again after you close it, that comes from LeonidaLoader and ps5debug, not FruitBasket. Restarting the console clears it.

## Apps

- **ps5-mvfg (fork)**: [my fork](https://github.com/hadobedo/ps5-mvfg) of Sword_PDF's [ps5-mvfg](https://github.com/mastersword64/ps5-mvfg)
  frame generation, with a phone menu. Works alongside ViceTuner, VI-Patch and GTA6-FM. I will switch it to Sword's
  version once my changes are merged.
- **[FruityMusic](https://github.com/hadobedo/FruityMusic)**: play Jellyfin, Plex or local music on the in-game radio.
- **[PedSwitcher](https://github.com/hadobedo/PedSwitcher)**: copy another ped's look onto Jason or Lucia.
- **[Gully Bird](https://github.com/hadobedo/GullyBird)**: flap a gull through the towers with Cross.
- **Hello World**: [SDK](#make-your-own-apps) example.

<p align="center">
  <img src="docs/readme/apps/mvfg.jpg" alt="ps5-mvfg (fork): the Frame Gen page" width="24%">
  <a href="https://github.com/hadobedo/FruityMusic"><img src="docs/readme/apps/fruitymusic.jpg" alt="FruityMusic: now playing" width="24%"></a>
  <a href="https://github.com/hadobedo/PedSwitcher"><img src="docs/readme/apps/pedswitcher.jpg" alt="PedSwitcher" width="24%"></a>
  <img src="docs/readme/apps/hello.jpg" alt="Hello World" width="24%">
</p>

My apps are in [FruitBasket-repo](https://github.com/hadobedo/FruitBasket-repo). **Want your app or menu in it? PLEASE open a PR!!!**
To add other repos, put their URLs in `/data/fruitbasket/sources.txt`, one per line.

## Make your own apps

Needs the [PS5 payload SDK](https://github.com/ps5-payload-dev/sdk), `python3` (numpy, Pillow) and `nasm`.

```sh
make                                  # everything
make send APP=hello PS5=192.168.1.x   # try an app without installing it
make repo REPO=../my-repo             # your own repo (push it to GitHub, add it as a source)
make release                          # FruitBasket.elf
```

Start with [docs/apps.md](docs/apps.md) and `apps/hello`. Also: [pages and tabs](docs/pages.md),
[payload menus](docs/menus.md), [the store](docs/store.md), [internals](docs/internals.md).

## Publish your app

Run `make release` in your app's folder and attach `build/install-<APP>.elf` to a GitHub release. That one file
installs offline, and the store reads your app from it too. Then PR a line into [`mirrors.json` in FruitBasket-repo](https://github.com/hadobedo/FruitBasket-repo/blob/main/mirrors.json):

```json
{"slug": "myapp", "github": "you/myapp", "install": "install-myapp.elf"}
```

That's it: the store page's description comes from your README, What's New from your release notes, and there's a
README page too. Details, and payloads without a phone app, in [docs/store.md](docs/store.md).

## Credits

- saurik's [Cydia](https://github.com/autopear/Cydia), the inspiration
- Sword_PDF for [ps5-mvfg](https://github.com/mastersword64/ps5-mvfg)
- [Bentley734](https://github.com/Bentley734) for fixes ([#1](https://github.com/hadobedo/FruitBasket/pull/1), [#2](https://github.com/hadobedo/FruitBasket/pull/2), [#4](https://github.com/hadobedo/FruitBasket/pull/4)), live pages with DualSense input ([#9](https://github.com/hadobedo/FruitBasket/pull/9)), and Digamma in the store plus the idea for keeping Circle in apps ([#11](https://github.com/hadobedo/FruitBasket/pull/11)), and the LeonidaLoader fix ([#10](https://github.com/hadobedo/FruitBasket/pull/10))
- [Simple Icons](https://simpleicons.org) (CC0), [PS5 payload SDK](https://github.com/ps5-payload-dev/sdk)
- Made by [Nick's Works](https://x.com/Nicks_Works) (me!)

GPL-3.0 ([LICENSE](LICENSE)).

Not affiliated with Rockstar Games, Take-Two or Sony. GTA and iFruit are trademarks of Take-Two Interactive.
