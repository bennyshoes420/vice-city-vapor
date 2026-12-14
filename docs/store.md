# Putting your app in the store

The short version: make a GitHub release with your installer, then add one line to
[`mirrors.json` in FruitBasket-repo](https://github.com/hadobedo/FruitBasket-repo/blob/main/mirrors.json). Everything
the store shows comes from things you already have: your app, your README and your release notes.

## 1. Release

Run `make release` in your app's folder and attach only `build/install-<APP>.elf` to a GitHub release. That one file
installs offline (send it to port 9021) and is what the store reads: the app, its `app.json` and its icon.

## 2. One line in mirrors.json

```json
{"slug": "myapp", "github": "you/MyApp", "install": "install-myapp.elf"}
```

`slug` is your app's slug, `install` the installer's exact asset name. FruitBasket-repo picks up each new release by
itself, within the hour (or at once if your release workflow sends it a `repository_dispatch` of type `release`).

## What the store shows, and where it comes from

| On the phone | Comes from | Override in `mirrors.json` |
| --- | --- | --- |
| Name, version, icon | your app (`App(name=..., version=..., icon=...)`) | |
| The line in the lists (95 characters) | `App(description=...)`, else your GitHub repo's About line | `"description"` |
| DESCRIPTION on the app's page | a `## Description` section in your README, else `App(depiction=...)`, else your README's opening (after the title, before the first other heading) | `"depiction"` |
| WHAT'S NEW | your release notes | |
| DEVELOPER | `App(author=...)`, else your GitHub account name | `"author"` |
| The README page | your README | |

Edits to your README show up within the hour, without a new release. Text is taken the way it reads on GitHub:
pictures, code blocks, HTML and links' addresses are left out, paragraphs are joined, lists stay.

Tips:

- Start your README with what the app does and a short feature list: that's the app's page in the store.
- Write release notes for players, as a short list. About 840 characters fit; longer notes are cut. The page shows the
  first three lines with "more" to open the rest; the description works the same way.
- The README page keeps headings (bold), paragraphs, lists and *italic*. The game's text has no underline or inline
  bold, so `**bold**` shows as plain text. Very long READMEs are cut at about 24 KB.
- FruitBasket before 0.2.7 shows only the first line of the description and What's New, and no README page.

## Apps that bring a payload

An app that needs a payload (FruityMusic and its radio) can carry it in its own installer, so one file installs
both. Set these in the app's Makefile, before `include .../sdk/app.mk`:

```make
INCLUDE_ELF := ../radio.elf      # the payload
INCLUDE_JSON := ../radio.json    # its app.json, "kind": "payload" (as for payload.mk below)
```

The installer writes the payload into its own folder first (phoned starts it by its usual rules), then the app.
Give both packages the same installer in `mirrors.json`:

```json
{"slug": "myapp", "github": "you/myapp", "install": "install-myapp.elf"},
{"slug": "myapp_radio", "github": "you/myapp", "install": "install-myapp.elf"}
```

An app lists the payloads it needs in `depends`; FruitBasket shows them under the app's Includes, with an on/off switch.

## Payloads without a phone app

A non-phone payload can use the same `install` mirror entry. Put its `slug`, `name`, `version`, `kind: "payload"`
and the fields below in a JSON file (plus optional `description`, `changes`, `homepage`, `restart`, `depends`).
After the payload's own build rules, include:

```make
PAYLOAD_ELF := radio.elf
PAYLOAD_JSON := radio.json
include /path/to/FruitBasket/sdk/payload.mk
```

`make release` builds `build/install-radio.elf`, with the payload and that JSON in the same version 1 TOC.
Publish just the installer. The mirror takes launch metadata from its JSON, not from `mirrors.json` or the release
title. Keep the JSON version in step with the phone app and release tag. A payload built on your own machine can
instead go in `repo/*.json` (`make repo`; fields in `sdk/tools/repo.py`).

The payload installer needs FruitBasket running to start it. It writes `app.elf` and `app.json` into the payload's
own folder, then leaves phoned to apply `start`, `stop`, `running` and `update`. It never sends the payload directly
to the loader or changes its on/off state. Allow about 10 seconds for phoned to notice an install. Existing
`disabled`, `stop`, `started` and `booted` files stay in place, so reinstalls keep the host's launch history.
Phone installers still start their app immediately; they don't fetch dependencies offline. Carry the payload the
app needs in its installer (`INCLUDE_ELF` / `INCLUDE_JSON` above), or send its own installer first.

| Field | |
|---|---|
| `start` | `boot`: before the game (from the next boot); `game`: with each game session; else at install |
| `stop` | `clean`: it watches `/data/fruitbasket/apps/<slug>/stop` and exits; `kill`: FruitBasket ends it by its `running` name (off, uninstall); else it runs until a restart |
| `update` | When a new build replaces a running copy. Default: once the game is closed (the user gets a PS5 notice to close it), phoned ends the old one per `stop` and sends the new one (no `stop`: it starts the next time it is sent). `takeover`: the same wait, but phoned just sends the new build and it replaces the old one itself (ps5-mvfg). `live`: at once, even mid-game - per `stop` if it has one, else the new build takes over itself. Only mark a payload `live` if it is fine being swapped while the game runs. FruitBasket shows which on the package page |
| `running` | How to tell it already runs, so it is never sent twice (sent by hand, or before FruitBasket): `name <process>` (a payload that names its thread), `udp <port>` / `tcp <port>` (its single-instance port on 127.0.0.1, tested by binding), `lock <file>` (`<pid> [<start µs>]`). `;` between; any one is enough |

Give a payload a single-instance check of its own and declare it in `running`.

## Testing without GitHub

Add `"file": "/path/to/build/install-myapp.elf"` to the install entry in a scratch `mirrors.json`, then run
`python3 sdk/tools/repo.py /path/to/scratch-repo --mirrors mirrors.json`. It reads that local installer and writes
normal repo files (no README or release notes: those come from GitHub). It doesn't send anything to a console. To see
the result on the console, serve the folder (`python3 -m http.server 8099` in it) and add `http://<your PC>:8099/` to
`/data/fruitbasket/sources.txt`. FruitBasket reloads its sources when that file changes.

## Hosting your own repo

```sh
make repo REPO=../my-repo        # your apps (apps/<name>), plus the mirrors in ../my-repo/mirrors.json if it has one
```

Push it to a public GitHub repo and add its page to `/data/fruitbasket/sources.txt`, one URL per line.

## The Packages format

A repo is a `Release` file (its name: `Origin: ...`) and a `Packages` file: one stanza per package, `Key: value`
lines, a blank line between stanzas, as in a Debian or Cydia repo. `repo.py` writes it; a hand-made repo can too.

| Field | |
| --- | --- |
| `Package`, `Name`, `Version`, `Date` | slug, name, version, release date |
| `Description` | one line for the lists |
| `Depiction`, `Changes` | the app page's DESCRIPTION and WHAT'S NEW. Several lines: start each extra line with a space, ` .` for an empty line |
| `Readme` | the README page: a markdown file in the repo using just `#` headings, paragraphs, `- ` lists and `*italic*` |
| `Author` | DEVELOPER |
| `Filename`, `Size`, `SHA256` | the ELF, relative to the repo |
| `Icon`, `IconSHA256` | its icon (`icon.bc7`) |
| `Kind`, `Depends`, `Start`, `Stop`, `Update`, `Running` | payloads: see the table above |

### How the mirror reads an installer

The mirror reads the installer's `.fruitbasket` section without running it, checks each part's SHA-256 and the
metadata's slug, and publishes the same app and icon files as a loose-file release. Rebuild older installers with
this SDK first; they have no package TOC. Existing `"app": "myapp.elf"` entries still work with loose app ELF,
`app.json` and optional `icon.bc7` assets. `"asset"` still names a payload's ELF without a phone app.
FruitBasket-repo adds each one's latest release by itself: hourly, or at once when the release sends it a
`repository_dispatch` of type `release`.
