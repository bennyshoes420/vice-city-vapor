# Internals

```
 apps (client.c + app.c)            host (phoned, host.c)            game
 ───────────────────────            ─────────────────────            ──────────────────────────────────
 register + screen file      ──►    app table, screens,   ── caves ─► LOAD 0x209de30  UI file loaded
 ints / texts, ping 1 s             values, grid                     EV   0x33ae110  script event
 ◄── button events                                                   WK   0x25ca33c  binding walker
     UDP 127.0.0.1:9120 (proto.h)                                    NT   0x71604f0  script thread
```

The host writes small code caves into free space in the game's code and hooks five sites (the fifth since 0.2), each through a springboard
that lets it replace the cave while the game runs (see Updating while the game runs). It talks to the caves through
a control block (CTL) in free memory. Apps talk to the host over UDP.

## Console files

```
/data/fruitbasket/
  phoned/         phoned.log, owner (newest host wins), triggers: stop, killgame
                  cleaned: the version whose first-run cleanup ran (cleanup_once: test leftovers, logsync,
                  the folders of apps that are gone when they hold only logs and run files)
                  switches (kept, not consumed): pages (page 1's icon count), no_pages, no_options,
                  no_fast_setup (the first phone open's setup as before 0.2.9), logsync (crash hunting),
                  no_toasts (game toasts off)
  apps/<slug>/    app.elf, app.json, <slug>.log, install.log, owner (newest run wins), triggers: stop
                  disabled: phoned doesn't start it
```

phoned has the FruitBasket app built in (`sdk/build/store.h`): at start it writes it to `apps/fruitbasket/` when it is
missing, older than the built-in copy, or damaged (`app.elf` doesn't match the `sha256` in its `app.json`, or, at the
same version, the built-in copy). A newer version from a repo is kept.

Autostart: 3 s after start, then every 2 s, phoned sends each `apps/*/app.elf` that isn't registered to the ELF
loader on 127.0.0.1:9021. At most 3 launches per app, 20 s apart; the count resets after the app has run for 60 s. An
app that sent BYE (stopped itself) is not restarted.

Installer (`sdk/runtime/install.c`, `make release`, every app but FruitBasket): embeds `app.elf`, `app.json` and optional `icon.bc7`, writes each to a temporary file
in the app's folder and renames it into place, then sends `app.elf` to the loader and shows a system toast. The old
run of the app sees a new `owner` token and exits.

The installer is also the store's release asset (`mirrors.json`'s `install` entry). `embed.py --installer` emits one
read-only ELF section named `.fruitbasket`; `sdk/tools/repo.py` reads it using the ELF64 little-endian section
table. A named section avoids scanning for a magic that could occur in app data, needs no post-link address patching,
and stores each embedded file only once. Keep section headers and `.fruitbasket` when distributing the installer.
Older installers without this section still run on consoles, but cannot use the `install` mirror path.

Version 1 of the section (all integers little-endian, no padding):

| Bytes | Meaning |
|---|---|
| 8 | Magic: `46 42 41 50 50 00 0d 0a` (`FBAPP\0\r\n`) |
| 4 | Version: 1 |
| 4 | Entry count: 2, or 3 with an icon |
| 52 per entry | Part type (uint32: 1 app ELF, 2 app.json, 3 icon.bc7, 4 included payload ELF, 5 its app.json; 4 and 5 come together), offset (uint64, relative to section start), size (uint64), SHA-256 (32 raw bytes) |
| remaining | Part bytes, each followed by a NUL excluded from its size and checksum |

The reader rejects unsupported versions, duplicate/unknown/missing parts, out-of-bounds or overlapping ranges,
checksum mismatches and a non-ELF app. The mirror also checks `app.json`'s slug before writing repo files. Checksums
detect corruption, not publisher identity. Installed file names, metadata and host protocol are unchanged; no console
upgrade is needed for this packaging change. Icons use the existing `<app>/icon.bc7` path used by store installs.

Payload installers use the same version 1 parts: type 1 is the payload ELF, type 2 its `app.json` with `kind: "payload"`.
`sdk/payload.mk` builds them with `APP_PAYLOAD` defined. The shared installer writes the existing files, but leaves
launch and replacement to phoned's `payload_once` / `payload_update`, including its game guard and single-instance
checks. It preserves on/off and launch history files. The `install` mirror dispatches on `kind`: absent means a phone
app, `payload` publishes the payload metadata (`start`, `stop`, `running`, `update`, etc.); other kinds are rejected.
No TOC version, host protocol, dependency handling or console layout change is needed.

Requirements: the client registers the "Needs" screen (one page, built from `requires`) in place of the app's pages
when `phone_require()` reports one missing for 3 s, under a new token; the host drops the old registration.

## UI files

The phone's screens are game UI files. The host replaces four of them as the game loads them:

- `phone_launcher`: adds a flow state for the app screen
- `homescreen_main`: app name label, Cross / Triangle hotkeys, the card
- `app_tile`: the grid icon, chosen by app id
- `app_sandbox_main`: the game's unused dev-app screen, which becomes the app's screen

Each app's `app_sandbox_main` is built entirely by the SDK (`App.build`) and sent by the app when it registers.

For the first three, the host carries an edit program per file (`phonekit/edits.py`, built from `framework.py`):
steps like "find the element named `GRD_AppName`, copy it, rename the copy, add it to the grid". The LOAD cave finds
each file by a name only that file holds (`framework.NEEDLES`), hands the original to the host and waits. The host
runs the program on it (`runtime/edit.c`) and answers with the edited file. If a step doesn't find what it expects,
the host logs why and the game keeps its own file. If the host doesn't answer within about 2 s, the cave gives up the
same way.

App screens and pages are found the same way, by their screen's element name, and replaced whole.

The build asserts that no game-loaded node reaches an app screen. `make check` (with `GTA6_UI_DIR`) runs each program
on the real file, checks every needle is unique, and audits the programs' fragments for game bytes.

## Models

The NT cave allocates five objects of the home screen's hint-widget class and registers them as binding roots:
`PhoneApp` and `PhoneAppUI` (the active app's values), `PhoneCard` and `PhoneCardUI` (the card app's values) and
`PhoneNav` (int 8 the page, int 9 the focus page, texts 4 and 5), and since 0.2.0 `PhoneExt` (int 10 the page again,
app int 4, texts 6 and 7) and `PhoneExt2` (app ints 5 and 6, texts 8 and 9). The host writes values with the game's own RawText
builder, a GC write barrier and a field-changed notice, which makes the bindings refresh.

The notice goes through the game's dispatcher (`0x2603f00`, keyed `{joaat("cellphone"), id}`), which gathers a
value's listeners into a 32-entry array on the stack with no bound check: more than 32 bindings to one value crashed
the game ~5 s after it changed (core dump: capacity 32, count 37).

Page values (single-screen apps): `vpage_set` writes int 8 and its copy int 10 (one frame), then 50 ms later int 9 twice (127, then the page): see
[pages.md](pages.md). The page value is written again whenever an app's screen comes up: it is shared by all apps.

## Grid

For each app, the NT cave allocates a grid item `{_cellphoneAppId, enabled}`. The G cave appends it to the home
screen's app list every time the phone opens. App ids are `0x1000 + glyph * 0x40 + slot`; `app_tile` picks the
icon from that range. The game doesn't name or launch these entries itself, so `homescreen_main` adds a name label and a
second Cross hotkey, enabled only while one of ours has focus.

## Lists

`ui.list_view` binds to 33 more objects of the same class, made by phoned the first time an app with a list sends its
rows (`PH_ROW` / `PH_ROWS`, `host.c` "list rows"): `PhoneRow0`..`PhoneRow31` (+8 int: 0 hidden, 1 shown, 1 + i icon i;
+0x18 int the value; +0x10 the title, +0x20 the second line) and `PhoneList` (+8 the selector's row, +0x18 how many
rows show). They're made one at a time through the NT cave's allocation (AREQ 1, ASEL 2, the grid's GC root slot), so
the NT cave didn't change. Their handle entries are kept at RENT with RID set: a phoned started later in the same game
adopts them (their names are taken). Every app shares them; the app on screen has its rows in them.

The writes go through the always-on hook, not the notify cave (it's full): the R cave (`r.asm`, at `0x805afc00`) runs
from the PP hook while RREQ is 1 and applies up to 16 entries `{object << 16 | field, int or text buffer}` from RDST
(texts from 8 buffers of 0x80 at RTXT, the RawText builder, barrier and notice as for app values). An entry whose
object isn't live is skipped and counted in RMISS; phoned sends it again. phoned never waits on it: it writes the next
request once RREQ is back to 0. A row's texts go in before its ints, so a row shows with its text. Moving the selector
writes PhoneList +8 as 63 (no row), the row, then 63 again: `setFocus` acts on a change of its index.

The rows need the PP hook, so `PH_CAP_ROWS` is only in the ack while it's on. phoned turns lists off for the rest of a
game (no cap: apps with a list show their Needs screen) when an object can't be made, one goes away, the row block isn't
zero or ours, or 20 requests in a row have skipped entries. `phoned/no_rows` at start turns them off altogether.

Row events: each row is focusable and selectable as `PHONE_ROW_<i>` (and posts `PHONE_ROWF_<i>` when it gets focus).
phoned sends them to the app on screen as `PH_EV_ROW` / `PH_EV_ROW_FOCUS` with the row in `pad[0]`.

### Later phone opens: ours after the game's own

The game fills a fresh home list over a few frames. Once phoned's objects exist (every open after the first), the G
cave was fast enough to find the list with 1 of the game's 14 apps and put ours second, the game's own after them
(and the page split, counting 1 game app, put nothing on page 2). The cave now only fills a fresh list once it has
`GWANT` (`CTL+0x76c`) of the game's apps: the count phoned knows (grid_learn's, then `GGAME`). When the open phone's
list stays short of it for 3 s (the story took an app away), phoned lowers it, so ours never wait for good.

## Game toasts (0.2.9, on unless `phoned/no_toasts` exists)

Apps can show the game's own notification at the top right (a toast: title and body) and its help text box at the top
left (`phone_toast`, `phone_help_text`; payloads `fb_toast`, `fb_help_text` in `fbcode.h`). Both are C++ feed items,
not script models: no GC, RawText or notice is involved. Checked offline in the 01.002.001 eboot (file offset
`0x4000` = `0x400000`) and a live snapshot taken at the title screen; not yet on a console.

How the game does it (the script natives `0xDEC439A6D9502CAB` / `0x808D0C83BECE7ACE`, handlers `0x7152980` / `0x71528a0`):

| step | toast (`0x25cc710`) | help text (`0x25cc430`) |
| --- | --- | --- |
| allocate | `0x46b700(0xc0)`: the game's operator new (the thread's allocator, `fs:[0] - 0x140`, or the default one) | `0x46b700(0x58)` |
| base constructor | `0x25cb260(item, 12, &data, class)`: zeroes, base vtables, `+0x40` channel, `+0x44` duration 0, `+0x4a` 1; field lookups only with a class (it reads one qword at `rdx` either way) | `0x25cb260(item, 4, ...)` |
| own part | vtables `0xa4fb3d0` / `0xa4e36d0`, `+0x50..+0xc0` zero, `+0x7d` 1, `+0x80` `0x0fffffff`; TitleRaw `+0x90`, DescriptionRaw `+0xa0` | vtables `0xa4e5e90` / `0xa4e5d70`, `+0x4c` 0, BodyRaw `+0x50` |
| texts | `0x25fe9b0(&field, str)`: strlen, the same allocator, copy (frees the old one) | the same |
| post | `0x25cc510(*(u64 *)0xc71f9c0, 12, item)`: the item's id, or 0 | channel 4 |

The feed owns the item from the post on: a refused one (the category filter at `mgr + 0x14b8`) or one that doesn't fit
the ring (`mgr + 0x1488` slots, 32 at the title screen) is deleted by the feed itself, and the item's deleting
destructor (vtable `+8`: `0x33a9e20` toast, `0x25c65a0` help) frees both strings. The game's own C++ posters (stunt
jumps, `0x4e3d3a0`) build the same item and post it without any script object. The manager pointer holds the static
object `0xb38e960`.

The FS cave (`fs.asm`, at `0x805afa00`, called by the always-on hook while FREQ is 1) does those steps with the class
0, the category `Toast_FeedCat_General` (`0x33104e7c`, toasts) and the duration phoned gives (5 s), and puts the post's
answer in FRES. It allocates nothing unless the game's manager pointer equals FMGR (the one phoned checked) and the
kind is 12 or 4 (FBAD counts those). An empty text leaves its field 0, as the game does for a missing one. The native
also takes the lock `0xeab6f10` around its work; the C++ posters don't, and the post itself is lock-free, so the cave
doesn't either.

phoned (`host.c` "game toasts") is the only writer of the feed block:

- `PH_TOAST` from any payload (like `PH_NATIVE`), answered at once by `PH_TOASTACK`: taken, or LIMITED (one per 2 s
  across every app), BUSY (one at a time), OFF, NOGAME, BAD. The same token and id again is the same request.
- It writes the request only while the game is in play (`live()` for `NC_SETTLE_S`, as apps' native calls), and drops
  it after 5 s otherwise. One the hook doesn't take in 2 s is withdrawn; 0.5 s later FDONE says whether it ran after all.
- Once per game, before anything is written: every address the cave uses is in the game address table and matched
  (`FEED_POST`, `FEED_BASE_CTOR`, `GAME_NEW`, `GAME_STR_ASSIGN`, `FEED_MGR`, the four vtables), 16 bytes at each of 8
  places in the game's own natives that call or load them (`FT_SITES`: the rel32 calls and leas pin the targets), the
  manager pointer is `0xb38e960`, and its ring looks set up. Any mismatch: off for that game (no `PH_CAP_TOAST`).
- The feed block must be zero or ours (FID) the first time, like the row block.
- `phoned/no_toasts` turns posting off (checked on every request, so it can be flipped while the game runs). Either way, phoned logs the manager pointer and its ring once per
  value per game (read only).
- `tests/game_toast_test.py` runs the real cave against stand-ins mapped at the game's addresses (stack alignment,
  every field, the fail-safe paths) and phoned's section against a fake game.

Show delay: the feed asks each toast (vtable `+0x60`, `0x3768960` -> `0x3768970`) whether its icon has streamed in,
and holds it until it has or until its clock at `+0x84` (the item's `+0x50` part's `+0x34`, plus each frame's time)
passes 3.0 s (`0xa07d534`). Our icons are in the gallery, which that check never sees as ready, so every toast waited
the full 3 s. The cave starts `+0x84` at 3.0: the toast slides in about 0.1-0.2 s after the post, icon and all
(filmed). Help text has no such check (`0x493c750` always says ready). Toasts for an app that was just installed
wait in phoned (up to 6 s) until its home icon is in the gallery, and the icon of an app that was just uninstalled
stays in the gallery until its toast is gone (`ft_holds`), so both show the app's own icon.

Console-checked (2026-12-13, 01.002.001): toasts and help text show, also while the phone is up. A toast's body wraps
to two lines and the game cuts the rest with "…". Toasts posted 2.5 s apart show one after another, each replacing the
last. The idle camera and cutscenes (black bars) hide the HUD and every toast with it.

The toast's right side is a picture slot (`IMG_Icon` in `hud/feeds/toast/toast_template`), an empty glossy frame when
nothing is set. The constructor's script fields: `+0x50` (8 bytes) is `IconTiledTextureId`, a game picture's key
(MurmurHash3 x64, as `picture.key()`; the stunt jump poster sets `0x45a6a00e796dd897`, a helmet); `+0x58` `_Txd`
(type `TxdHashString`, 8 bytes) is `IconTXD`, the dictionary's key, the same MurmurHash3 key; `+0x60` `_Txn` (type
`HashString`) is `IconTXN`, the texture's joaat. With a dictionary that isn't loaded the slot shows white. phoned
fills `+0x58` / `+0x60` (FTXD, FTXN) with the posting app's home icon (`ICONS[k].key` / `.member`: the gallery
dictionary and its texture share the name) while it's ready in the gallery (`ot_icon`), else FruitBasket's, else
nothing; `+0x50` stays 0. There's also `Toast_FeedCat_Skinny` (`0xfdeccf42`, `toast_skinny_template`), untried. Not
known yet: what a help text's duration 0 means, and the HUD font's glyphs past ASCII.

## Home screen pages (0.2.9, on unless `phoned/no_pages` exists)

Page 1 holds 16 icons (4 rows of 4) under the card, 20 when no app has the card (it's about 1.5 icon rows tall). A
5th row under the card sat under the name pill and the page dots on the console. With more, our apps past that go to a second page:

- Page 1 is the game's own list as always: its apps, then as many of ours as fit (`pages_take` in `grid_tick`). The
  game's list is never cut; ours are just not appended.
- Page 2 is `WPAN_Custom_Page2` (`framework._pages`): a copy of `WPAN_AppList`'s wrap panel with 8 tiles of our own,
  added last to the grid like the card. Tile `i` shows the icon in its int and posts `PHONE_PG_<i>` when focused; phoned
  treats that as a grid focus on the app in slot `i` (name label, Cross opens it).
- Values: five objects of the models' class that phoned makes and names (`PG_NAMES`): `PhoneHome` (int 0 the page: 0
  no page 2, 1, 2; int 1 the focus) and `PhoneTiles0..3` (two tiles' icons each: glyph + 1, 0 hides the tile).
  phoned writes them to the control block (`PGVAL`, `PGENT`, `PGTY`, a generation in `PGREQ`) and the G cave
  (`g.asm pgsvc`, at the start of each `gappend`) writes the ones that differ, after checking each object's class,
  and posts their notices. None of the game's fields (`_tabCount`, `_currentTab`, `_focusedIndex`) are written.
- L1 / R1: a tab control on the home screen (`customtab`, `HashParameter HOME_TAB`), enabled while there's a page 2.
  The game's own `ChangePage` stays bound to its `_tabCount`. The game's page dots (`PAN_PageList`, `PRE_Pip1..8`)
  are rebound to `PhoneHome`'s page and start hidden. They move from grid row 8 (the name pill's) to row 9 at the
  bottom (64 px with pages), so the pill sits right above them. (The pill moved up into row 6 instead crashed the game as
  the home screen loaded: a grid in that AUTO row.)
- Focus after a page change: the page value first, then the focus value goes 127 → 0 → 127 (each page's wrap panel
  has a `setFocus` bound to it), as `FPAGE` does for app pages.
- The page goes back to 1 whenever the game's list is made again (`GCNT` moves: the phone opened, an app came or went).
- `phoned/pages` may hold a number: how many icons page 1 holds (4..32; default 16 with the card, 20 without). A small one shows page 2 with few
  apps. `no_pages` turns it all off; the layout only changes when the game loads the home screen (a game restart).
- `phoned/pages.state`: the session, whether this game got the paged home screen, and the objects' handle entries, so
  a phoned taking over keeps them (a name can't be registered twice in a session).

D-pad right off page 1's last icon goes to page 2's first, left off the first goes back (looping). Page 2's icons
are painted with each app's own icon (their texture name comes from the tile's model). Not done: Circle on page 2
going back to page 1 (it does what Circle always does there).

## First phone open (0.2.9)

Everything phoned makes in the game is made of a class it can only learn once the phone's UI binds, so the one-time
setup can't start before the first phone open of a game:

| step | needs | gated on |
| --- | --- | --- |
| models (`model_tick`, `ui_tick`: class read, 7 allocations) | the hint-widget class (`g_htype`) | the walker: the home screen's hint widget binds when the phone opens (nothing else binds it before) |
| grid entry objects (`grid_tick`: item + box per app id) | the item and box types (`g_gity`, `g_gbty`) | the walker's app-list hit (the home screen binds as the phone opens), `grid_learn`; `live()` |
| page objects (`pages_alloc`, 5), row objects (`rows_make`, 33) | `g_htype` | `live()`, the models first (they share AREQ and HSLOT3) |
| painted icons (owntex submit) | the gallery manager, the edited `app_tile` | `live()` and the phone seen (`g_phoneseen`), NCREQ 1 only |
| apps' native calls | | `live()` for `NC_SETTLE_S` (10 s) |

`live()` is `g_mstate == 4 && g_mreg && g_ust[1] == 4`: PhoneApp and PhoneAppUI registered. The allocations
themselves only need a script thread (the NT cave, one AREQ per run); the classes are what needs the phone.

Why the classes aren't found another way: they are script-heap objects made with the session (a loading change frees
them: `g_mlost`), so their address isn't the build's. phoned can't read that region (the NT cave copies a class for it,
AREQ 5), so checking a remembered address means the game reading it, and reading a freed class faulted the game (exit
0x8b). Looking one up in the game's type registry would be a new call into the game on the script thread that nothing
has tested. Icons: asking for a picture on the always-on hook during the game's start (its save-slot scan) took the
console down once, so a new icon is still only asked for through the phone's own hook with the phone out. Page 2
shows a painted icon only if it came in before the home screen was built, so on the first open it shows the glyph.

What phoned does instead (`first_open.h`, `tests/first_open_test.py`), host-only, no cave or control-block change:

- 1 ms polls while the setup chain moves (`fo_fast`: AREQ changed in the last 0.5 s), so each step follows the last
  at once instead of on the next 20 ms poll. A request the cave doesn't take (the phone closed) goes back to 20 ms.
- The game's own apps are counted in the list `grid_learn` reads (`g_glgame`), so the page split is known before
  the first list (GGAME only comes from the G cave once a list of ours is in). GGAME wins once it's there.
- The first list waits (`fo_hold`, at most `FO_HOLD_MAX` 3 s) while page 2 is wanted and its objects or the count
  aren't there, or an app's painted icon is on its way (`ot_icon_coming`). Such an app gets no grid objects for its
  glyph's id meanwhile (they were made, then made again for the icon's id). So the first list goes in once, with
  the final split and the icons: before, it went 7 -> 7 -> 2 apps, each a visible rebuild of the list.
- After 3 s it lists what there is, as before ("grid: stopped waiting after 3 s (...)"), and a later change lists
  again. Only the game's first list (and the first after the game freed the models) waits: after that every change
  is listed at once, as before (an app that left goes at once). phoned logs "grid: the first list of this game, N s after the phone opened".
- `phoned/no_fast_setup` (checked every second): none of the above, the lazy path as before.

Still one AREQ in flight, made by the NT cave only (it's full: 1901 of 1904 bytes). Serving the unnamed grid
allocations from the always-on hook too would allow more than one per frame, but its script thread's heap context
(AHEAP, the handle table phoned reads) and the binding-root registration from another script are untested.

## Events

A button posts a CELLPHONE script event with its name's hash. The EV cave copies script events to a ring. The host
sends each one to the active app.

## Game build check

At install, the host reads the title's content version from its `param.json` and a CRC-32C of 64 code bytes after
each hook site (`SITES` in `host.c`). On a mismatch it logs one line and installs nothing.

## Game addresses

`sdk/game/<content version>.txt` is the table apps share (`phone_sym`, `fb_sym`): `NAME ADDRESS BYTES`, the first 16
bytes at the address, or `NAME ADDRESS @SITE BYTES` for writable data and vtables (their bytes change, or are filled in
as the game loads), checked at an instruction that refers to them. `sdk/tools/gametable.py` builds phoned's copy
(`build/gamesyms.h`), checks the files (`make test`), and with the game's own eboot verifies them or adds entries
(it finds the @site itself). Only these 16-byte signatures come from the game.

Once per game process (`sym_tick`) phoned picks the table of the game's version (not readable: the one that matches
best), reads each entry's 16 bytes through its page tables and writes `/data/fruitbasket/phoned/syms`: `game <pid>
<version>`, then `NAME 0x<address>` for each match (`# left out: NAME` for the others; the first 8 also go to its
log). A mod's jump there doesn't make a mismatch: a hook-site write's bytes are compared as the ones it replaced
(the ledger), and a `jmp rel32` at the start that leaves the game's code (`0x400000`-`0x93692dc`), with the nops
after it, is skipped and the rest compared (8 bytes at least). FruityMusic chains to another mod's jump like that at
`RADIO_STATION_TRACK`, so its ledger bytes are that mod's jump. No game: `game 0`. A file rather than a message: apps read it from any thread, even while phoned is busy, and
`fb_sym` checks the pid, so an address from an older game process is never handed out.

The 01.002.001 table's bytes come from the unpacked eboot.bin (all `PPSA38500-v*.originals` copies are the same file;
phoned's five site CRCs match it). It holds PedSwitcher's natives and FruityMusic's functions, vtables and data.
Moving the apps to it is their own later step. `tests/gametable_test.py` checks the files and phoned's check.

## Updating while the game runs

Each hook site jumps to a fixed springboard entry (`sb.asm`, `spring.inc`, at `0x805ae000`, 4 × 0x40). The entry
counts the thread in (SBIN), runs the hook's code only while the host has it on (SBEN), and the code jumps back to the
entry's tail, which counts the thread out and runs the site's displaced instructions. Springboards and sites are
written once per game and never change after that. Everything behind them can be replaced while the game runs:

1. SBEN 0 for the hook. Threads arriving now run the game's own code.
2. Wait until SBIN is 0. A thread counts itself in with a locked add before it reads SBEN, so once the host has
   cleared SBEN and then reads 0, no thread is in the code and none can enter it. (The host waits up to 5 s: a load
   waiting on an edit spins ~2 s. It tries three times, then leaves the hook off until the game restarts.)
3. Rewrite the code in place.
4. Wait 20 ms (`SETTLE_US`), then SBEN 1. A CPU can fetch the old code ahead of the count-in; it still reads SBEN 0
   and takes the tail if SBEN stays 0 longer than it runs ahead. `tests/springboard_test.py` crashes without the wait.

A new phoned does this per hook whose code differs from its build (NT also replaces G, which only runs inside NT). If
the control block's layout differs (`CTL_LAYOUT`, a hash of every CTL name the caves and `host.c` define, written to
CTLVER), it turns every hook off, resets the control block (keeping the registered models and the session id) and
rewrites all of them.

A phoned with the same springboards (`FBSPRING:<SB_ID>` in its ELF) takes over at once when installed mid-game;
otherwise, or with `restart: required`, it waits for the game to close. The screens the game already showed this
session go to `phoned/seen` (keyed by SESSION in the control block), so the new phoned keeps showing those builds.
While it waits, the running phoned posts a PS5 notification ("close the game to finish the update"). 0.1 posts it only
for `restart: required`, so the 0.2.0 package is published as `required` (`repo/phoned.json`): an update from 0.1
always needs the game closed. Set it back to `recommended` for the next release, or 0.2 hosts wait instead of swapping.

Stopping phoned turns every hook off and leaves the springboards. A game whose sites hold anything else (hooks from a
FruitBasket before springboards) is refused until it restarts; `phoned/stale` lists `phoned` meanwhile.

Frozen (changing them needs a game restart, and the next phoned refuses the session until then): `sb.asm`,
`spring.inc` (springboard and code addresses), SBIN/SBEN/CTLVER/SESSION, and the kept model cells
(`0xf80–0x1080`, MENT `0x3d0–0x400`).

App updates: the game keeps what it resolved for a screen (by its file and root element name) for the whole session,
and another layout under the same root name made it fault in a binding's value copy (exit 0x8b). So each build's
screens are named `SCRN_App_<Slug>_<crc of the default layout>` (phonekit `root_tag`; variants share the name, the
Needs screen adds `n`), the app registers with `PH_REG_TAGGED`, and the host shows a new build at once. An app built
before that keeps the build the game showed first until the game restarts (`seen_check`). Each build placed takes new
room in the 4 MB app area (append-only); when it is full, a new build waits for the next game.

FruitBasket's own update: 3 s after you leave FruitBasket the host sends the new `app.elf` (`pending_live`); it takes
the owner token, the old run exits, and it re-registers in one step like any updated app. (Stopping the old run first
emptied the app list for ~2 s while FruitBasket's screen was still loaded, which crashed the game once.)

An app registering again while it is shown (a restart, its Needs screen, an update) keeps its tile and its screen: the
new registration is staged (`g_stage`) and replaces the old one in the same slot once its screen is complete
(`stage_swap`). Dropping it first emptied its tile and screen entry for a moment, and with the phone opening right
then the game crashed (FruityMusic's radio restarting). The old run is not timed out while its replacement is staged.

Still needs a game restart: the framework UI edits (the game loads those files once).

## Native calls

A game function runs on the script thread through the NC block: the handler (NCFN), the argument count and slots
(NCARGC, NCARGS), then NCREQ. A cave claims it (NCREQ 2), calls `NCFN(ctx)`, puts the result in NCRET, and sets NCREQ
3. The block holds one call.

Since 0.2.9 phoned is the only writer (`nq_*` / `nc_*` in `host.c`). Apps send `PH_NATIVE` (`phone_native`, payloads
`fb_native`); phoned answers `PH_NATIVEACK` with `PH_NATIVE_QUEUED` at once (the client knows it's alive), then the
result. Each client call has its own socket, so the answer reaches the thread that asked. The client sends again every
second; the same token and id is one call, run once, and a finished call's answer is kept 10 s for a lost reply.

- One queue of 16 for every app and phoned's own calls (data space, GPU memory: `nq_own`), which go first. Otherwise
  first come, first served.
- One call at a time, moved on one step per main-loop pass (`nq_tick`), never waited on: written (NCREQ 1 / 4) →
  taken (2) → done (3: NCRET and the argument slots read back, NCREQ 0).
- A call not taken by its deadline (default 20 s from when phoned got it, at most 120 s) is withdrawn (NCREQ 0). For
  0.15 s after that nothing new is written: a cave that took it just before the withdrawal still finishes it (NCDONE
  moves, NCREQ 3, our NCFN) and its result counts.
- A call taken and not done a second past its deadline answers TIMEOUT, and the block stays held until the cave lets
  go: nothing is ever written over a running call.
- A game change ends queued and running calls with NOGAME (`nq_game_gone`). Calls are refused until the new game's
  hooks are in.
- Payloads that write the block themselves (PedSwitcher 0.1.5; deprecated, one more release): phoned writes only while
  NCREQ is 0 or 3, waits 0.1 s before taking over a result that isn't its own (another NCFN), and answers BUSY if one
  writes over its call. The two can still collide in the moment between their checks and their writes, as before.
- `tests/native_test.py`: two apps and phoned's own calls at once, withdrawals, a game change mid-call, a call that
  never ends, an old payload's raw call, a full queue, an older phoned.

The block's address is in `/data/fruitbasket/phoned/ctl` (`ctl <address> <layout>`, written when phoned starts): read
it with `fb_ctl()` (`fbcode.h`) and add the `FB_NC_*` offsets (`proto.h`). Never hard-code it: 0.2.2 and older had the
control block at `0xE7C2000`, and FruityMusic's radio and PedSwitcher wrote it there. phoned 0.2.3 doesn't start their
older builds (`CTL_MIN` in `host.c`), and asks a running one to stop.

| NCREQ | served by | where it runs |
| --- | --- | --- |
| 1 | the NT cave | the phone's script, only while the phone is out |
| 4 | the PP cave (FruitBasket 0.2) | any running script, phone out or not: only the script NCSID when that is set |

The PP cave hooks PLAYER_PED_ID's handler (`0x707c1d0`), which running scripts call every frame. NCBEAT counts the
calls that reach it, so an app can tell it is live. NCSEEN holds the script ids it saw recently, in slot `id & 7`.
After a call, NCWHO holds the script id it ran on, and NCVIA is 2. An app clears NCVIA before it sets NCREQ.

Pin calls with side effects to one long-lived script. Spawning, hiding, freezing or claiming a ped is done for the
script the call runs on. A short-lived script cleans these up when it ends, and only the same script can undo them.
The script id is the game's own (`0x561a70`): `fs:[0] - 0x180 → +8 → +0x350`. `phoned/version` lists `nc` when the
running phoned has the PP cave. While the PP hook is on, phoned writes `phoned/nc` every 5 s with: calls/s, NCDONE,
NCWHO, NCVIA and the 8 NCSEEN ids.

The PP hook has its own springboard block, SPRING2, with its own SBIN2 and SBEN2. A 0.2 phoned that takes over a game
hooked by a pre-0.2.0 test build adds it while the game runs. It writes the code first, then the springboard, then the site, with
SBEN2 at 0 until the hook is settled.

## Options on a live page

On 01.002.001, `0x880f83b` passes pad 0 (`0xe463630`) to `0x88123b0`, which saves it in RBX.
Three other pads follow at intervals of `0x5c0`. The update copies held (+0x30) to previous (+0x34)
and clears held at `0x8812540`. The successful read rotates Options from `0x0008` to `0x0800`.
Verified offline in the eboot with file offset `0x4000` mapped at `0x400000`.

```text
08812650  81 e1 00 01 00 00    and ecx,0x100
08812656  0f b7 c0             movzx eax,ax
08812659  09 c8                or eax,ecx
0881265b  09 d0                or eax,edx
0881265d  89 43 30             mov [rbx+0x30],eax
08812660  0f b6 85 68 ff ff ff movzx eax,byte [rbp-0x98]
```

[options.asm](../sdk/runtime/options.asm) replays the first five instructions and resumes at `0x8812660`.
Its control-block address is a movabs immediate: the code space is execute-only, and the first build, which read the
address from data after its own code, crashed the game on its first frame (0.2.9 test, twice).
Only the six-byte AND becomes a rel32 jump and NOP, in one aligned eight-byte write. A thread already
past it can finish the original sequence. No direct branch into the replaced instruction was found
in the routine. The cave saves the final OR's flags, preserves its ECX result, RDX and R8, balances the
stack and leaves SIMD registers alone. EAX dies at the following MOVZX. Only pad 0 can lose bit 0x800.
The previous word and the other three pads stay on the game's path.

On first focus of an opted-in app, phoned checks all 16 bytes, uses the code pool and hook ledger
(`fb.options.v1`), and leaves the jump installed for the game. A takeover accepts only identical code
at the expected destination. No live rewrite. Missing space, a mismatch or `phoned/no_options` leaves
capture off. Stopping or replacing phoned clears the heartbeat. The cave passes through with zero or
mismatched session, zero heartbeat, or unsigned TSC age over 300 million ticks. This assumes a common
TSC across cores. Check its timing on hardware.

[The pad feed](../sdk/runtime/foreground_pad.h) waits for a fresh neutral sample with the live page
visible, custom app focused, no pending grid focus and app traffic within 350 ms. It renews the heartbeat
while samples advance at least every 120 ms. It merges the original Options bit before byte swapping.
A tap between polls sends a down packet before the release. Multiple taps between polls can coalesce.
Leaving the page releases capture immediately, so leaving mid-hold may give the game a new pause edge.
The actual pause reader and closing the phone without a navigation event still need console checks.

## CTL map

The control block is at `0x8073e000`, 0x1080 bytes (`ctl.inc`), shared by the host, the caves and apps (`phoned/ctl`).
It's the free end of libSceNpCppWebApi.prx's data page: the module whose code end holds our code space (mapped at
`0x801a0000`). Its writable segment is `+0x59c000`–`+0x59d860` and its 16 KB page ends at `+0x5a0000`, so
`0x8073d860`–`0x80740000` is mapped and writable for the game (the same page as the module's own data) and outside
anything the module has. phoned checks it before its first write: readable, writable in the game's VM map, zero or ours.

It's above 2 GB, so the caves reach it RIP-relative: `ctl.inc` writes `CTL` from the file's start (`$$`) and the caves
use `DEFAULT REL`. An index register or an immediate can't be RIP-relative: nasm then quietly encodes a sign-extended
32-bit address. Load the address first (`lea rax, [GTAB]`, then `[rax+r9]`). `mkcaves.py` fails the build if a cave
holds a control-block address as an absolute.

Before 0.2.3 it was at `0xE7C2000` in the eboot's bss (issue #8). That looked free (zero, and nothing points into it),
but it's the middle of the game's table of 4-float values at `0xE3BF370`–`0xE3CF370` in the eboot file (+ `0x400000`
loaded: `0xE7BF370`–`0xE7CF370`). The game appends to it as it meets new values (`0x394d626` in the file, 0x1000
entries of 16 bytes): our block was entries 713–776, which loading a save reaches. Zero at game start is no proof.

App values (ints) reach the game through a mirror: phoned writes the latest of all 14 at VDATA (VS1, the data, VS2,
as three writes) and doesn't wait. The notify code applies the slots that changed (`nt.asm` vsvc) and sets VDONE once
all of them went in; a slot whose model isn't live is tried again on the next run. It runs from the notify site and
from the always-on hook (through `NT_SVC`): the notify site only runs when some script posts a notice, which some
situations do every frame and others not at all, so values used to wait for seconds while an app animated. Before
0.2.3 phoned sent one request (WREQ) and waited for the cave to take it, which capped an app at about 24 updates a
second. `fpage_tick` waits for VDONE (`applied()`), not for the write.

| offset | what |
| --- | --- |
| `0x000–0x020` | load cave: READY, CALLS, BUF, ALLOC, CLAIM, NTAB, WAITS |
| `0x040–0x140` | file table, 4 × 0x40 (layout in `load.asm`): needle, file, edit state, the original |
| `0x140–0x340` | 4 × 0x80 text buffers |
| `0x340–0x3c8` | grid handles, count, arrays grown |
| `0x3d0–0x400` | card and page model handles (MENT, MSLOT, MENT4) |
| `0x400–0x420` | PhoneExt / PhoneExt2 handles (MENT4 + 8, + 0x10; MSLOT5) |
| `0x420–0x4bc` | the values: VS1, VS2, VDONE, VLOCK; VDATA (mask, gen, 14 values); VAPP, VGENA (`nt.asm` vsvc) |
| `0x500–0x540` | text requests, walker hits, ring index |
| `0x540–0x650` | load log ring (diagnostics) |
| `0x6d0–0x6e4` | Options capture. Host TSC heartbeat (u64), cave sample at 0x6d8 (held u16, Options press count u16, sequence u32 in one aligned store), host session copy at 0x6e0 (u32). Keep these offsets while the optional jump is installed. |
| `0x700–0x764` | grid state, model owner |
| `0x770–0x7d0` | home screen pages: PGREQ, PGDONE, PGTY, PGENT (5 handle entries), PGVAL (10 values) |
| `0x7f0–0x7f8` | CTLVER (control-block layout), SESSION (game session id) |
| `0x800–0xc40` | event ring |
| `0xc40–0xe40` | walker ring |
| `0xe40–0xe98` | native call (NCREQ, NCARGC, NCFN, NCRET; NCSID, NCWHO, NCVIA, NCBEAT, NCSEEN; arguments at `0x650–0x6d0`): phoned writes it (apps: `PH_NATIVE`) |
| `0xe98–0xea0` | always-on hook's springboard: SBIN2, SBEN2 |
| `0xea8–0xee0` | native call: NCCTX, NCDONE |
| `0xee0–0xf00` | springboards: SBIN, SBEN (4 × u32 each: nt, load, ev, wk) |
| `0xf00–0x1080` | notices, model requests |
| `0x1100–0x1800` | list rows, past CTL_N in the same free page: RREQ, RDONE, RMISS, RID; RDST (16 entries), RENT (33 handle entries), RTXT (8 × 0x80). phoned checks it once a game: zero or ours (RID) |
| `0x1800–0x1b00` | game toasts (`fs.asm`): FREQ, FKIND, FRES, FDONE, FID, FBAD at `0x1800–0x1818`, FMGR (u64) `0x1818`, FDUR `0x1820`, FCAT `0x1824`, FTXT (2 × 0x100) `0x1900`. phoned checks it once a game: zero or ours (FID) |

A 0.2.0 host keeps 0x3d0–0x420 across a layout reset. An older host taking over in the same game session keeps only
0x3d0–0x400 and zeroes PhoneExt's and PhoneExt2's GC root slots: going back to an older phoned needs a game restart.

Caves: phoned's code is in the top 8 KB of the code space below (`spring.inc`): springboards `0x805ae000`, always-on
springboard `0x805ae100`, NT `0x805ae200`, G `0x805aea00`, LOAD `0x805af100`, EV `0x805af500`, WK `0x805af600`, PP
`0x805af700` (to `0x805af8c0`; up to `0x805afa00` is room to grow), FS `0x805afa00` (game toasts, to `0x805afc00`), R
`0x805afc00` (list rows, to `0x805aff00`). R and FS are written and compared with the always-on hook that calls them. The host only writes a cave whose area is free or already
holds our code, and only when that module is the known build. Before 0.2.0 phoned's code was in the eboot's code
padding (`0x9369b00`–`0x936bbc0`; the eboot is mapped at `0x400000`, its padding is `0x93692dc`–`0x936c000`), which is
also where VI-Patch, GTAVI Unlock FPS and frame generation put theirs (their lists use eboot-relative addresses:
+ `0x400000`); every one of phoned's caves there overlapped a VI-Patch feature (Gyro aim, Freecam, Custom radio, the
Lucia swaps). A game hooked at the old addresses keeps its hooks until it restarts; a 0.2.0 phoned waits for that.

## Code space for apps

Payloads that hook the game themselves don't pick places in that padding: they ask phoned (`fbcode.h`:
`fb_code_alloc`, header-only, for any payload; `phone_code_alloc` in apps). Its pool is the free end of the game module
mapped at `0x801a0000`: its code ends at `0x805ac04e` (phoned checks its last 16 bytes), its code mapping at
`0x805b0000`, ~16 KB nobody uses. Apps get `0x805ac0c0`–`0x805ae000` (~8 KB); phoned's own code is above. It's in rel32 reach of eboot code above `0x5b0000` (`near`: phoned checks).

- `PH_CODE` (tag, len, near) → `PH_CODEACK` (address, status); no registration, any process.
- Blocks are 64-aligned with 64 bytes between them, and only where the game's bytes are 0 / CC. A new block holds ud2
  until its owner writes it.
- The same tag in the same game process gets the same block back. The ledger is `<phoned>/code` (`pid`, then
  `address length tag`), so a phoned taking over keeps it. Nothing is freed until the game closes.
- Code there is execute-only: data goes in writable game memory, not in the block.
- `PH_CODEW` (tag, offset, bytes, optional old bytes) → `PH_CODEACK`: phoned writes into the block of that tag in
  this game process, through its own page tables of the game (found again for each game: an app's kept page-table
  root goes stale when the game restarts), without changing the protection, and reads it back. A byte is replaced
  only if it is ud2 filler, what phoned last wrote there this game, the same byte, or the old byte sent; else
  `PH_CODE_BUSY` and nothing is written. `fb_code_write` sends long images in pieces.
- `PH_RODATAW` (tag, address, 1..64 new bytes, the old ones) → `PH_CODEACK`: phoned writes the game's read-only data
  for an app (vtables, tables), compare-and-write, through its page tables. Only the eboot's read-only ranges
  (01.002.001's program headers, +0x400000: `.rodata` `0x936c000`–`0xa2c8ec0`, read-only after load
  `0xa2cc000`–`0xa7f0000`), never code, and only with the game module of the known build. One tag per range for the
  game's run (`<phoned>/rodata`: `pid`, then `address length tag original-bytes`); the original bytes back end it.
- `PH_HOOKW` (tag, address, 1..16 new bytes, the old ones) → `PH_CODEACK`: phoned writes a payload's jump at its
  hook site, compare-and-write, through its page tables. Only the eboot's code (`0x400000`–`0x93692dc`, not the padding
  after it), never phoned's own hook sites (with the 64 bytes after each that it checks) or the code space. The bytes
  must sit in one aligned 8-byte word, written as that whole word (one store: a thread running the site sees all old or
  all new), and read back; anything else is `PH_CODE_BAD`. One tag per range for the game's run (`<phoned>/hooks`, the
  same format as `rodata`); the original bytes back end it. Each write and release is logged. `PH_CAP_HOOKW`.
- Acks carry the game's process id (`ph_ack.game`, `ph_codeack.game`); phoned acks every app at once when it changes,
  and the client turns a change into `PHONE_EV_GAME` (`phone_game_pid()`; payloads: `fb_game_pid()`).

Data (`fb_data_alloc`, `phone_data_alloc`, `PH_DATA`): no fixed "free" area of the game's writable memory is proven
unused (VI-Patch and frame generation keep their state at the end of the eboot's `.bss`), so phoned gets 64 KB of the
game's own heap once per game process: `operator new` (load.asm's `NEWF`) called on a script thread through the
always-on hook (`NCREQ 4`, through the native-call queue: a `PH_DATA` asked meanwhile is answered when the heap has
answered, up to 3 s), via a 23-byte thunk in the code space (`fb.newthunk`). It needs that hook running. Blocks
are 16-aligned and zeroed when new, by tag like code; the ledger's `D` line is the heap block, `d` lines are the blocks.
- `tests/codepool_test.py` runs both allocators on a made-up game.

## After a game update

The host refuses to run on another version. The UI edits go by element names, so they often carry over. To port
it, recheck:

- the hook sites, cave areas, CTL and the game functions the caves call (`runtime/*.asm`, `host.c`)
- `GAME_VERSION` and the `SITES` CRCs in `host.c`
- a new `sdk/game/<version>.txt`: find each name again, then `sdk/tools/gametable.py add <eboot> <table> NAME 0xADDR ...`
  and `gametable.py verify`. Every app that uses `phone_sym` then works without its own update
- `make check GTA6_UI_DIR=<folder>`: it names any element the edits no longer find. The folder is the phone UI
  archive extracted from your own copy with [vicerpf](https://github.com/0x000NULL/vicerpf):
  `vicerpf extract data.rpf -o ui -r` (without a vicerpf name list), then `ui/data.rpf/7586dd004de05e68.rpf`

## Rules learned the hard way

- Never write into a swapped UI file at runtime. Everything live goes through the models.
- Focusable elements need distinct names. The game finds focus targets by name.
- A page must replace the screen, not open beneath it, or the old screen keeps the input.
- A scene state needs a loader above it that lists its file, or the link stalls.
- Don't insert containers before the game's own in the home grid: its scripts index them.
- Game app ids are hashes compared as int32. Bound the tile's id compares on both sides.
- A selectable behavior on a grid tile takes Cross from the whole home screen.
- Don't add navigable containers next to the app grid. Focus gets trapped.
- Never reference borrowed 128 × 128 textures from the home-screen tile: the game crashes.
- A picture is painted once per texture memory. The host repaints it (at most every 5 s, at most 6 times at one
  address) only when its pixels change under the same texture: either the game re-uploaded it, or that memory now
  belongs to something else. A shared texture (`picture.SHARED`) is painted by one app, the lowest app slot holding it;
  two apps whose copies differed (an app built against an older SDK) repainted it in turn ~4 times a second for hours.
  Two apps whose builds picked the same `picture.POOL` texture (each app picks without knowing the others) share it:
  the app on screen paints it, else whichever painted it last. Neither app's pictures are refused.
  The texture's original pixels are kept once, never another app's copy.
- A horizontal stack of auto-width labels doesn't render.
- Model names are binding roots for the whole session. The host keeps and re-adopts them when it restarts.
- The game can free the models mid-session (a loading or session change). The host then rebuilds the models and grid objects.
- No more than 32 bindings to one value in a screen.
- The game keeps the first screen of a name it showed in a session: a different build of it later made the game exit (0x8b = 128 + SIGSEGV: the game's own fault handler, no dump; the fault is in a binding's value copy, `0x2368f50`). The host keeps showing that build (its latest variant) until the game restarts; the app reports a build id (hash of its default screen) on registration. Build id 0 (a Needs screen, or an app from before build ids) isn't tracked: hashing the bytes took FruityFish's Needs screen and its app for two builds.
- Hide with `Visible`, not alpha: an element at alpha 0 keeps the focus and the input.
- A disabled navigable keeps the focus.
- `setFocus` acts on a change of its index, and only takes the focus if its navigable has it or nothing has.
- After two game crashes in a row, reboot before sending payloads: one left over from the crashed game attached to the next.
  phoned enforces it: when a game it hooked leaves a dump (`/user/devlog/system/sce_coredumps.0/PPSA38500_<epoch>`,
  there from the crash until ~3 s after the process ends, so polled while the game runs), it counts a crash. A session
  that ends without one resets the count. At 2 in a row it hooks nothing and starts no game payloads until the console
  reboots (`phoned/crashed` holds the boot time and the count; create `phoned/unguard` to lift it).

## phoned updates

phoned is the repo package `phoned` (`Kind: host`, repo/phoned.json; its version FB_VERSION (a test build of the same version takes over by its build stamp), `make -C sdk`
writes build/phoned.version). FruitBasket installs it to `apps/phoned/` like any package; phoned's autostart skips it.
A phoned hands over to a newer installed one (sends it to the ELF loader, exits when it writes `phoned/owner`): at start,
so an old ELF sent at boot runs the newest; after an install, once the game isn't running. One that doesn't take over in
10 s goes to `phoned/bad` and isn't tried again. `Restart: required` also shows a PS5 notification when it's installed
mid-game. `phoned/apps` lists the apps registered right now (`slug<TAB>name<TAB>version`, the version from 0.2 apps). FruitBasket's
Installed lists those with no `app.elf` (sent straight to the ELF loader) like any other: Uninstall stops it and removes
its folder. `phoned/stale` lists what waits for a restart (apps kept on an old screen, `phoned`); FruitBasket shows
**Restart** on those rows and the reason on their page. `phoned/version`: the running phoned's version, then `hot` (a newer phoned takes over while the game runs) and `apps` (app updates show at once, FruitBasket's own once you leave it): FruitBasket's update texts.

FruitBasket's own Includes is FruitBasket system (phoned): no switch; an update shows on FruitBasket's row and its
Update installs both. It isn't listed apart (app.c `deps_for`).
