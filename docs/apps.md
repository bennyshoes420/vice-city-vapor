# Writing an app

An app is a folder with three files:

- `Makefile`: two lines
- `layout.py`: the screens, in Python, run at build time
- `app.c`: the logic, in C, running on the console

Start from `apps/hello`:

```sh
cp -r apps/hello apps/myapp
cd apps/myapp
# Makefile:  APP := myapp
# layout.py: App(name='My App', slug='myapp', glyph='audio_play')
make && make send PS5=192.168.1.x    # run it once
make release                         # build/install-myapp.elf: installs it, phoned starts it at every boot
```

The host (`phoned`) must already be running. Apps never need a game restart.

An installed app lives in `/data/fruitbasket/apps/<slug>/`: `app.elf`, `app.json` (name, slug, version, requires),
optional `icon.bc7`, its log and its own files. `phoned` starts every installed app when it starts and restarts an app that dies (up to
3 times). An app that stops itself (`stop` trigger) stays stopped. A file named `disabled` in the folder skips it.

### SDK version

The app's start log and `app.json` (`"sdk"`) show which SDK built it (`FB_SDK_VERSION` in `proto.h`).
For a separate payload, add `-I<FruitBasket>/sdk/runtime` to your compiler flags, replacing `<FruitBasket>` with
the path to your FruitBasket submodule. Include `fbcode.h`, `proto.h` or `fbgame.h` directly. No copies needed.

## layout.py

```python
from phonekit import App
from phonekit.ui import *

app = App(name='Hello World', slug='hello', glyph='APP_ICON_AI_ASSISTANT_SMALL')

@app.screen
def screen():
    return stack('STACK_Hello', [
        label('TXT_Hello', 'Hello, world!', 'WIDGET_HEADER_TEXT', LP(ha='HALIGN_CENTER'), size=72),
        label('TXT_Uptime', ' ', binding=bind_text(TEXT(0))),
        meter('METER_Taps', 640, 16, binding=bind_meter(INT(0), INT(1))),
        stack('STACK_Buttons', [button('HELLO_TAP', 'Tap me', 320, 120), button('HELLO_RESET', 'Reset', 220, 120)],
              horizontal=True, behaviors=[row_nav()]),
    ])

if __name__ == '__main__':
    app.main()
```

### App(...)

| argument | meaning |
| --- | --- |
| `name` | Header text and grid label. Up to 47 bytes. |
| `slug` | Id, `[a-z0-9_]`, up to 23 chars. Also the app's folder on the console: `/data/fruitbasket/apps/<slug>/`. A second payload with the same slug replaces the first. |
| `glyph` | Pick a fallback icon from [`phonekit.framework.GLYPHS`](../sdk/layout/phonekit/framework.py). |
| `icon` | An image file for the home screen and store. The phone shows `glyph` while it loads or if the file is missing. |
| `card`, `card_art`, `card_controls` | Put the app on the home-screen card, with optional art and prev / play-pause / next buttons. |
| `header_color`, `background`, `header_bg`, `header_text_color` | Game color names. `background` and `header_bg` can be functions of the page number. |
| `title`, `header_style`, `header_items` | Header text, text style, and extra elements over the header. |
| `about` | A dict (`by`, `links`, `note`): adds an About page as page 7. |
| `version` | Version string, default `'0.1'`. In `app.json` and the log. |
| `author` | Who made it. The store shows it next to the version and on the app's page. |
| `description` | One line for the store's lists. They show 95 characters. |
| `depiction` | A few lines about the app for its store page (`'\n'` between lines). Usually not needed: the store uses your README's opening. See [the store](store.md#what-the-store-shows-and-where-it-comes-from). |
| `changes` | What's new in this version. The store uses your release notes instead, so you usually leave this empty. |
| `credits` | lines shown small and centred at the end of every page, e.g. `['Created by @me on X']`; `credits_color` sets their color |
| `requires` | `[(what, where)]`: things the app needs, e.g. `[('MVFG', 'github.com/Swordpdf/ps5-mvfg')]`. While `app.c` reports one missing, the app shows a "Needs" screen listing them. |
| `keep_circle` | Pages where Circle stays with the app instead of going back, e.g. a game page that reads Circle with `phone_pad_state()`. The app leaves the page itself with `phone_page()` (needs FruitBasket 0.2.5). |

### Elements

Sizes are layout units. The screen is about 864 × 1536.

| function | what |
| --- | --- |
| `label(name, raw, style, lp, color=, size=, binding=, halign=)` | text |
| `image(name, texture, lp, color=, flip=, binding=)` | a game texture, or one of your pictures |
| `rect(name, color=, radius=, lp=)` | a filled rectangle |
| `panel(name, children, lp)` | children stacked on top of each other |
| `stack(name, children, lp, horizontal=, padding=, behaviors=)` | children in a column or row |
| `meter(name, w, h, color=, track=)` | a progress bar |
| `button(EVENT, text, w, h, bg=, fg=, size=, enabled=)` | Cross sends `EV_<EVENT>` to `app_event` |
| `switch(name, on)` | an on/off pill |
| `LP(w, h, ha=, va=, m=(l, t, r, b))`, `CENTER(w, h)`, `FILL()` | layout parameters |

Behaviors: `row_nav(restore=)` moves Left / Right through a row. `nav(None)` makes a column the D-pad steps through.
`adjustable(ev)` sends Left / Right as events. `marquee()` scrolls long text.

**Grayed-out buttons.** Give `button`, `look.cell` or `look.bar_button` an `enabled=` and it goes gray while that's
off. Cross does nothing on it then, and its hint leaves the prompt bar. `enabled=INT(0)` is on while int 0 is 1;
`(INT(0), 3)` while it's 3; `(INT(0), 0, 'GREATER')` while it's above 0 (also `NOT_EQUAL`, `LESS`, `LESS_EQUAL`,
`GREATER_EQUAL`). Set the int from C with `phone_int`. To keep Cross working on a gray one (to say why it can't
be used, say), add `off_selectable=True`. For your own elements, `enabled_if(...)` as a panel's `binding=`
turns Cross off the same way and `shown_if(...)` swaps in a gray copy.

```python
button('MY_SAVE', 'Save', 300, 100, enabled=INT(1))      # gray, and Cross does nothing, until phone_int(1, 1)
```

Each element needs a name, unique among its siblings. Focusable elements need names that are unique on the page; the
build stops otherwise.

Text codes in a `rich=True` label (measured on the phone; others in the game's files did nothing there):

| code | does |
| --- | --- |
| `~n~` | a new line |
| `~COLOR_<name>~` | the game color that follows, e.g. `~COLOR_PHONE_OS_BLUE~`; `~s~` goes back to the label's color |
| `~t~`, `~f~`, `~o~` | gray, light blue, pink |
| `~i~` | italic on; the next `~i~` turns it off (`~s~` doesn't) |
| `~U~` | the **whole** label bold, wherever it is. There's no inline bold, underline or size: use a separate label |
| `~INPUT_<name>~` | a controller button's glyph |

A `~` that isn't a code breaks the codes after it, so replace stray ones in text you didn't write.

Long text: `label(..., wrap=True)` word-wraps at the label's width, `ellipsis=True` ends a too-long line in "…", `fit=True` shrinks the text until it fits. A left-, right- or centre-aligned label with any of these is stretched to its parent's width and aligns its text instead.

### FruitBasket's look

`phonekit.look` gives any app FruitBasket's look: a nav bar with the page title (and About), grouped table cells, and
a tab bar with drawn icons. `apps/hello` (one page) and `apps/mvfg` (tabs) use it.

```python
from phonekit import App, look
app = App(..., **look.app_args(tabs=len(TABS)))
look.use(app, {0: 'Home', 1: 'Settings'}, [('Home', 'home'), ('Settings', 'sliders')])
look.group('Main', [look.cell('ROW_A', 'Name', value_binding=bind_text(TEXT(0)), ev='MY_EV'), ...])
```

Icons: `home`, `apps`, `sparkle`, `sliders`, `patch`, `expand`, `info`, `back`.

`look.made_with()` is an underlined "Made with FruitBasket SDK" link for the bottom of the main page. Cross opens
the SDK's GitHub page in the browser.

### Live values

Each app has 6 ints (0–2, 4–6) and 10 texts (0–9). Bind them in the layout with `INT(i)` and `TEXT(i)`. Set them from C.
Ints 4–6 and texts 6–9 need FruitBasket 0.2.0 (see Limits). Text 3 is
the card model's and the game cuts it short (a 90-byte text showed as "INCLUDE…"): put long texts in 0–2, 4 or 5; ints are shared by every binding on the screen (32 at most each).

| binding | effect |
| --- | --- |
| `bind_text(TEXT(i))` | a label shows text i |
| `bind('RawText', INT(i), time=True)` | a label shows int i (milliseconds) as m:ss |
| `bind_meter(INT(a), INT(b))` | a meter shows a of b |
| `bind_alpha(INT(i), {0: 0, 1: 100}, default=0)` | opacity by value: show/hide, or swap two icons |
| `bind_if('Visible', INT(i), 1, op='NOT_EQUAL')` | any bool property from a comparison |

Widgets for values (one app event each: D-pad Left posts it with `PHONE_EV_LEFT`, Right and Cross without):

| Widget | |
|---|---|
| `stepper('Name', 'EV', 'Title', binding=bind_text(TEXT(i)))` | title, then round − / + keys around the value; `minus='\u2039', plus='\u203a'` for a list of choices; no title: just the keys and the value |
| `slider('Name', 'EV', 'Title', INT(a), INT(b), binding=..., hint='...')` | title and value, then − key, a track (a of b), + key, then the hint |

The keys light up while the row has focus. In `app_event()`, `phone_repeat()` counts how many times the same event and
direction arrived just before, each within 0.35 s (`PHONE_REPEAT_S`). It is 0 on a fresh press and rises while the
button is held or tapped quickly. Use it for fine steps on a tap and coarse steps while held:
`step = r < 3 ? 1 : r < 10 ? 10 : 25` (FruityMusic's delay).

Rich labels (`rich=True`) take the game's codes: `~n~` new line, `~COLOR_PHONE_OS_BLUE~...~s~` a color.

A text holds up to 511 bytes, and `~n~` breaks the line, so a list is one multi-line label over a column of focusable
rows. A line of text is 51 units tall at 38 pt. Make each row a whole number of lines tall, or the text drifts off
the rows. See FruityMusic's `phone/layout.py` ([FruityMusic](https://github.com/hadobedo/FruityMusic)). With
FruitBasket 0.2.9 you can use a real list instead (see [Lists](#lists)).

### Lists

`list_view('LIST_Songs', rows=24, icons=[...], value='number')` puts a list on the page. It has up to 32 rows and you
fill them from C. Each row has an icon, a title, a second line and a value on the right. The D-pad steps through the
rows and the page scrolls with the selector.

```c
phone_list_row(0, i, 2, "Apples", "Row 1 of 24");   // icon 2 = the second of icons=[...], 0 = no icon
phone_list_value(0, i, 7);                          // the number on the right
phone_list_count(0, 12);                            // rows 0-11 show, the rest are hidden
phone_list_focus(0, 0);                             // move the selector to row 0
```

In `app_event()`, Cross on a row gives `PHONE_EV_ROW(i)` and the selector landing on a row gives
`PHONE_EV_ROW_FOCUS(i)`. Check them with `PHONE_EV_IS_ROW(ev)` / `PHONE_EV_IS_ROW_FOCUS(ev)` and get the row with
`PHONE_EV_ROW_OF(ev)`. They don't count toward your 96 events.

- `icons`: game texture names or `app.picture()` names
- `value`: `None`, `'number'` (up to `value_max`), `'time'` (milliseconds as m:ss) or `'meter'` (a bar out of `value_max`)
- `empty='Nothing here yet'` shows a text while there are no rows. `subtitle=False` drops the second line,
  `chevron=False` the arrow
- `row=` draws your own row content instead (see the docstring in [ui.py](../sdk/layout/phonekit/ui.py))

Texts are up to 255 bytes each. Only change what changed: the rows go out a few at a time, and setting a row to the
same text again costs nothing.

One list per app. The rows belong to FruitBasket and every app shares them, so the app on screen gets them.
Lists need FruitBasket 0.2.9, and the build adds that requirement. On an older FruitBasket the app shows its Needs
screen. To show something else there, use `list_view(..., required=False)` and check `phone_lists_supported()`.

`apps/listdemo` is a full example. Preview it with `python3 sdk/tools/render.py apps/listdemo --rows 8`.

A known quirk: the game's D-pad only jumps to rows that are on screen, so wrapping from the top to the bottom of a long
list can land a row or so short of the last one.

### Text input

`phone_text_input(title, initial, max_chars)` opens the PS5 keyboard at the bottom of the screen, over the game. The
player types, then presses Done or backs out. Call it from `app_tick` or `app_event`. It returns at once; when the
keyboard closes you get `PHONE_EV_TEXT`:

```c
if (phone_text_input("Search songs", "", 64) != 0) show_error();   // BUSY / FAILED right away; 0: opening

void app_event(int ev) {
    if (ev == PHONE_EV_TEXT) {
        char text[PHONE_TEXT_MAX * 3 + 1];
        if (phone_text_input_result(text, sizeof text) == PHONE_TEXT_OK) search(text);   // UTF-8
    }
}
```

`initial` fills the box to start with (pass the last search to let the player edit it). `max_chars` is up to 255
(0 means 255). The result is `PHONE_TEXT_OK`, `PHONE_TEXT_CANCELLED`, or an error: `PHONE_TEXT_BUSY` (a keyboard is
already open), `PHONE_TEXT_NOGAME` (no game, or a game build FruitBasket doesn't know) or `PHONE_TEXT_FAILED`.

One keyboard at a time. It works with the phone open or closed. The game pauses its scripts while the keyboard is up,
so your app's native calls wait until it closes. It needs FruitBasket 0.2.9.
[apps/imetest](../apps/imetest) is a small test app.

### Pages

Page 0 is `@app.screen`. Add up to 15 more with `@app.page(n)` (more than 7: FruitBasket 0.2.0). All pages are built into one screen and switched by a
value write (no load, no flash). `page_link(n)` opens page n, `parents={page: parent}` sets where Circle goes,
`tab_hotkey=<tabs>` makes L1 / R1 switch tabs. `phone_page(n)` in `app.c` shows page n (its index, as `PHONE_EV_PAGE`
counts) while the app is on screen, e.g. a details page for the row just pressed. A screen may bind any one value at
most 32 times; the build checks, and moves the page value's bindings past 32 to its copy (`ui.PAGE2()`).
See [Pages, tabs and selection](pages.md). `apps/fruitbasket` has a full example: a tab bar, grouped cells, paged
lists filled by `app.c`, a details page.

### Pictures

With the 0.2.5 SDK and host, give any app its own home icon with `App(icon='icon.png', ...)`.
The game creates a separate 256 × 256 image for each app. You can use `app.icon_texture` in
`image()` to show it inside your app too. Rebuild older apps to get this. Existing builds keep their old icons.
Up to eight apps can have one. The icon is made the first time the phone is opened in a game session, so the tile
shows `glyph` for a moment before it switches.

For the old behavior, create an empty `/data/fruitbasket/phoned/no_owned_icons` before starting
`phoned`. Remove it before the next start to turn custom icons back on.

`tex = app.picture('file.png', 128)` returns a texture name for `image()`. These pictures still borrow from
[`picture.POOL`](../sdk/layout/phonekit/picture.py). The home icon uses the last of your app's 24 picture slots
and leaves the pool free for other pictures. Keep image files out of the repo unless you own them.

`phone_picture(i, bc7, size)` swaps a picture for new pixels (about twice a second at most). For moving pictures use
`phone_frame(i, bc7, size)` once per frame, up to 30 fps, and only while the app is on screen (`phone_shown()`).
Home icons are static. Set `CFLAGS += -DPHONE_TICK_S=0.03` in the Makefile so `app_tick()` runs often enough.
FruitBasket 0.2.4 can buffer up to four moving pictures at once, or two at 256 × 256. When the buffers are full,
other pictures may tear. Older hosts show about 2 frames a second.

To show frames together with this tick's integers, call `phone_sync_frames(mask)` before `phone_frame()` in
`app_tick()`. Set bit `i` for each picture slot you want to include (up to four). Check `PH_CAP_COMMIT` for
128 × 128 frames and `PH_CAP_COMMIT_64K` for 256 × 256 or for slots declared with `app.picture(None, slot=...)`.
Those slots borrow a picture only while the app is shown. Call `phone_sync_frames(0)` to stop grouping updates.

Apps running together can't hold the same texture: the host refuses it to the app that registers second, which then
shows the other app's images. Every app picks from the same pool in the same order, so give an app with its own
pictures a reserved set (`picture.RESERVED`). Images every app draws the same (link logos, look's back chevron) use
`picture.SHARED`. Build every app against the same SDK: an older copy's logo pixels differ, and only one app paints a
shared texture.

### Live pages and controller input

For a single-screen app, set `APP_CFLAGS := -DPHONE_LIVE_PAGE=1` before including [sdk/app.mk](../sdk/app.mk).
The number is the page index, starting at 0. This reserves picture slot 0 for that page. Register a 256 × 256
still with `app.picture('cover.png', 256)` before adding other pictures. Since SDK 0.2.5, that first picture
gets slot 0 even if you set `App(icon=...)`. Use the name returned by `app.picture()` for the live image.

Check `phone_live_picture_supported()` after registration. Older hosts return 0 and keep the still.
While `phone_live_picture_visible()` is true, send up to 30 frames a second with
`phone_picture(0, pixels, 65536)`. Use 256 × 256 BC7 mode 6 in the same order as
[`picture.bc7()`](../sdk/layout/phonekit/picture.py). The client ticks faster on this page. Pace your frames
with the time passed to `app_tick()`. Only the latest frame waits to go out. `phone_picture(0, NULL, 0)`
discards it. The host puts the still back when you leave the page. Other picture slots work as usual.

For DualSense buttons, also set `APP_CFLAGS += -DPHONE_LIVE_PAD=1`. Call `phone_pad_state(&held, &pressed)`
with two `uint16_t` values. Check the [`PHONE_PAD_*` bits](../sdk/runtime/phone.h) in `held` for buttons down
now and in `pressed` for new presses since your last read. Release all buttons after opening the page so the
opening press stays out of the app. Without a fresh sample the call returns 0 and clears both values.
Phone navigation still works. Putting the phone away without a navigation event still needs a console test.

### Options as Start

For a live game page, add both flags alongside your existing `PHONE_LIVE_PAGE` setting.

```make
APP_CFLAGS += -DPHONE_LIVE_PAD=1 -DPHONE_LIVE_OPTIONS=1
```

Check `phone_host_caps() & PH_CAP_OPTIONS` ([proto.h](../sdk/runtime/proto.h)) while the page is open.
When available, use `pressed & PHONE_PAD_OPTIONS` for Start and `held & PHONE_PAD_OPTIONS` for a long press.
Release all buttons once after opening the page. Only the focused live page can take Options.
Older hosts and hosts with capture off still let the game use Options, so keep another way to press Start.

This is experimental. The game may still open its pause menu if it reads Options elsewhere.
Create `/data/fruitbasket/phoned/no_options` to turn capture off. The running host checks about once a second.
Remove it and start phoned again to try capture again.

### Events

`button('HELLO_TAP', ...)` gives `EV_HELLO_TAP` in `build/app_gen.h`. Event names are global in the game, so prefix
them with your app's name. Up to 96 per app (more than 32 need FruitBasket 0.2).

## app.c

```c
#include "phone.h"
#include "app_gen.h"

void app_init(void) { phone_text(1, "Tapped 0 times"); }
void app_tick(double now) { }
void app_event(int ev) { if (ev == EV_HELLO_TAP) { } }
```

`app_init` runs once at start, `app_tick` about 10 times a second, `app_event` on each button press. Values go out
once a tick; `CFLAGS += -DPHONE_TICK_S=0.04` in the Makefile (after the include) ticks faster.

| call | what |
| --- | --- |
| `phone_int(i, v)`, `phone_text(i, s)` | set a live value, any time |
| `phone_live()` | 1 while the app is on the phone |
| `phone_focused()` | 1 while its grid icon has focus |
| `phone_shown()` | 1 while the app's screen is on the phone, 0 when not (`PHONE_EV_SHOWN` / `PHONE_EV_HIDDEN` come on each change). -1: the host can't say. 0.2.4 hosts |
| `phone_card_hotkey(on)` | Triangle on the home screen opens the card app |
| `phone_card_show(on)` | show (1, default) or hide (0) the card app's card on the home screen |
| `phone_code_alloc(tag, len, near)` | executable space in the game for the app's own hooks: an address, or 0 (`phone_code_status()`). Same tag, same block for the game's run. Rules: `fbcode.h`. 0.2 hosts |
| `phone_data_alloc(tag, len)` | writable game memory for those hooks' data (zeroed, 16-aligned), same tag same block: never fixed `.bss` places (other mods keep their state there). 0.2 hosts |
| `phone_code_write(tag, off, bytes, n, old)` | phoned writes your code into your block (never write game code yourself: a page-table root from an earlier game process writes nowhere). Each byte replaced must be ud2 filler, phoned's last write there or the same byte; `old` (or NULL): the bytes you wrote before, after phoned restarted. `PH_CODE_OK` or `PH_CODE_*`. 0.2 hosts |
| `phone_rodata_write(tag, addr, bytes, old, n)` | phoned changes 1..64 bytes of the game's read-only data (a vtable entry, a table) if they're `old` now: no page-table code in apps. Not code, not writable data. One tag owns a range for the game's run; writing the original back ends it. `PH_CODE_RANGE`: not read-only data. 0.2 hosts |
| `phone_hook_write(tag, site, bytes, old, n)` | phoned writes your jump at your hook site in the game's code, if the bytes there are `old` now. See [Hook sites](#hook-sites). 0.2.9 hosts |
| `phone_game_pid()` | the game's process id (0: none). `PHONE_EV_GAME` comes when it changes: drop what you kept of the old game. 0.2 hosts |
| `phone_log(fmt, ...)` | write to `/data/fruitbasket/apps/<slug>/<slug>.log` |
| `phone_trigger(name)` | 1 once if the file `<dir>/<name>` exists, which is then deleted |
| `phone_require(i, met)` | requirement `i` of `requires` is there or not. Missing for 3 s: the Needs screen replaces the app's screens. Never reported: met |
| `phone_variant(v)` | with `@app.variant` in layout.py: 1 registers the variant screens (e.g. a light theme), 0 the defaults. Applied once the app has been left for 2 s |
| `phone_needs()` | 1 while the Needs screen is up |

Extra events: `PHONE_EV_PAGE(n)` when page n comes on screen, `PHONE_EV_CARD_PREV` / `_PLAYPAUSE` / `_NEXT` from the
card, `PHONE_EV_SHOWN` / `PHONE_EV_HIDDEN` when the app's screen comes on or goes away (start and stop anything that's only
for the screen, like animations, there), `PHONE_EV_GAME` when the game process changes, and `ev | PHONE_EV_LEFT` for Left on an adjustable row.

The rest is plain C on the PS5 payload SDK: sockets, files and threads all work.

### Settings

Read settings in `app_init` and change them in `app_event` (any thread works):

```c
int volume = phone_pref_int("volume", 80);
char name[64];
phone_pref_text("station", name, sizeof name, "Radio");
phone_pref_set_int("volume", volume + 1);
phone_pref_set_text("station", "Jazz");
```

The first read or change loads `settings.txt` in your app's folder, one `key=value` per line. Missing keys and
bad numbers give you the default. Changes save together half a second after the last change and when the app stops.
Call `phone_pref_save()` to save now. Set and save return 0 on success or -1 on failure.

Up to 64 settings. Keys are 1–63 bytes without `=`. Values can be empty or up to 255 bytes. Keep both on one line.

### Notifications

`phone_notify("Download finished")` shows a PS5 popup over the game, even with the phone closed.
It doesn't add a message to GTA's phone feed. Use UTF-8. Messages longer than 3074 bytes get cut
at a character boundary.

Zero means the PS5 accepted the request. Each running app can send one popup every three seconds.
Extra calls return `-2` and leave a line in the app log. Other nonzero results mean an error.
Plain payloads can call `fb_notify(message)` from [fbnotify.h](../sdk/runtime/fbnotify.h) with the same limit.

#### The game's own toasts and help text

FruitBasket 0.2.9 can also show GTA's own notifications, the ones the game uses itself:

```c
phone_toast("FruitBasket", "Download finished");   // the toast at the top right: a title and a body, about 5 seconds
phone_help_text("Press Cross to start");            // the help box at the top left
```

They show with the phone open or closed. Use UTF-8, up to 255 bytes each (longer text is cut at a character). A toast
can have an empty title or body, not both. One goes through every 2 seconds, for all apps together.

The game shows two lines of a toast's body and cuts the rest with "…", so keep it short. Toasts posted close together
show one after another.

**Which one to use:**

- **Toast** (top right, title and body): something happened that the player should know about, even if they're not
  looking at your app. An app installed or updated, an update that needs a game restart, a download or a long job
  finished, a new high score. Put your app's name in the title.
- **Help text** (top left, text only): a short hint about what the player is doing right now, the way GTA uses it for
  controls. "Press Options to pause", "Hold L3 to switch back", "Saved to slot 1", "Couldn't reach the server". It
  doesn't say which app it's from, so only use it while your app is the one in use.
- **`phone_notify`** (the PS5's own popup): for things that have to show up even when game toasts are off or on an
  older FruitBasket.

Don't post more than you need: the game shows one at a time, and toasts from all apps share the same 2-second limit.

Both return as soon as FruitBasket answers, normally in a few milliseconds (about 2.4 seconds if FruitBasket isn't
running). `0` means FruitBasket has it and the game should show it within a few frames. If the game isn't
in play yet (still loading), it's dropped after 5 seconds. Otherwise you get one of these:

| Result | Why |
| --- | --- |
| `PHONE_TOAST_LIMITED` | another toast went out less than 2 seconds ago |
| `PHONE_TOAST_BUSY` | another app's toast is on its way |
| `PHONE_TOAST_OFF` | this FruitBasket doesn't show game toasts (older, turned off, or another game build) |
| `PHONE_TOAST_NOGAME` | no game running |
| `PHONE_TOAST_BAD` | no text |
| `PHONE_TOAST_NOHOST` | FruitBasket didn't answer |

A toast shows your app's home screen icon on its right (FruitBasket's if your app has none).
`phone_toasts_supported()` says whether they're on (players can turn them off with `phoned/no_toasts`). Keep
`phone_notify` for anything that has to show up. They don't show while GTA hides its HUD (cutscenes, the idle camera). Plain
payloads can call `fb_toast(title, body)` and `fb_help_text(text)` from [fbcode.h](../sdk/runtime/fbcode.h).
[apps/toasttest](../apps/toasttest) is a small test app.

### App audio

Players set the TV and controller volume and the controller delay in
**FruitBasket → Credits & Settings → App audio**. When your app plays is up to you.

Call `phone_audio_open(flags)` after registration in `app_tick`. Keep the positive
handle. Each app gets one stream. A return of `-1` means invalid flags, an open
stream already, an older host or no ready audio service. Let the app work silently.

- Choose `PHONE_AUDIO_TV`, `PHONE_AUDIO_PAD` or both with `|`. Add at most one
  flag for when it plays: `PHONE_AUDIO_APP_SHOWN` (default) while your screen is
  up, `PHONE_AUDIO_PHONE_SHOWN` while the phone is out, or `PHONE_AUDIO_BACKGROUND`
  any time your app runs, phone away too. To stop, pause or close the stream.
- `phone_audio_write(h, pcm, frames)` takes 48 kHz signed 16-bit stereo samples,
  left then right. It returns frames sent (up to 512), 0 if paused or unavailable,
  or -1 for bad input. Sending doesn't guarantee playback. Pace continuous sound
  yourself and drop missed frames.
- `phone_audio_pause(h, 1)` discards queued sound. Resume with
  `phone_audio_pause(h, 0)`. Release the handle with `phone_audio_close(h)`.
  Both functions return 0 on success or -1 on error.

A short sound effect, played from `app_tick` (Beep Test and [Gully Bird](https://github.com/hadobedo/GullyBird) do
the same with several sounds mixed together):

```c
static int snd = -1;                 // the stream, opened once
static const int16_t *fx; static int fx_left;   // the effect playing: 48 kHz stereo samples, frames left

void app_tick(double now) {
    if (snd < 0 && (phone_host_caps() & PH_CAP_AUDIO)) snd = phone_audio_open(PHONE_AUDIO_TV | PHONE_AUDIO_PAD);
    if (snd > 0 && fx_left > 0) {
        int n = phone_audio_write(snd, fx, fx_left < 512 ? fx_left : 512);   // up to 512 frames (~10 ms) a call
        if (n > 0) { fx += 2 * n; fx_left -= n; }
    }
}
```

Send about as much as plays between two calls (48 frames a millisecond) and keep only a block or two ahead: more
than about 30 ms queued drops what's waiting, and sound is never played late. Convert your files to 48 kHz 16-bit stereo when you build
(`ffmpeg -i in.ogg -ar 48000 -ac 2 -f s16le out.raw`) and embed them.

The speaker service adds about 20 ms of queue delay before any delay the player
sets. It feeds only the TV and controller speaker. Sounds have no position in the
game world. The v8 service shares both outputs with FruityMusic and accepts
multiple clients, including older v7 clients. On an older v7 service there's
only one stereo mix, so TV takes priority when the two outputs need different
sound. See [Beep Test](../apps/beeptest/app.c) for a local example.

### The game's memory

```c
uint32_t v;
if (phone_game_read(0x1234560, &v, 4) == PHONE_GAME_OK) { ... }
phone_game_write(0x1234560, &v, 4);
```

`phone_game_read(addr, buf, n)` and `phone_game_write(addr, buf, n)` copy to and from the running game. They return
`PHONE_GAME_OK`, or `PHONE_GAME_GONE` (no game, or the host hasn't said which yet), `PHONE_GAME_FAULT` (the address
isn't mapped, or the game just closed) or `PHONE_GAME_WRONG` (below). Write only the game's writable data, never its
code: for your own code use `phone_code_alloc` and `phone_code_write`, and for the jump into it
[`phone_hook_write`](#hook-sites). Drop any addresses you kept when `PHONE_EV_GAME` comes.

They work from any thread. Every app links a lock around the payload SDK's kernel calls
([kwrap.c](../sdk/runtime/kwrap.c)), so your own `kernel_proc_copyout` / `copyin` calls are safe too. Without it, two
threads reading the game at once have frozen the console. Rebuild older apps to get it.

Addresses change with every game update, so say which build yours are for: `App(game='01.002.001')`. On any other
build the app shows its Needs screen ("GTA VI 1.2.1") and `phone_game_write` returns `PHONE_GAME_WRONG`. It does the
same while the game's version can't be read. Reads still work.
`phone_game_version()` gives the running game's version, and `phone_game_supported()` is 1 when it's yours, 0 when
it isn't and -1 while it isn't known.

A payload without the phone (no `client.c`) gets the same from [fbgame.h](../sdk/runtime/fbgame.h)
(`fb_game_read(pid, ...)`, `fb_game_version()`) and the lock from [sdk/kwrap.mk](../sdk/kwrap.mk).

### Hook sites

```c
uint8_t orig[8], jmp[8];                                   // orig: what's at the site now (read it first)
jmp[0] = 0xE9; int32_t rel = (int32_t)(cave - (SITE + 5)); memcpy(jmp + 1, &rel, 4); memcpy(jmp + 5, orig + 5, 3);
phone_hook_write("myapp.hook", SITE, jmp, orig, 8);        // in
phone_hook_write("myapp.hook", SITE, orig, jmp, 8);        // out again
```

Let phoned put the jump into your code (`phone_code_alloc`) at the site in the game's code, instead of writing game code
yourself. phoned writes only if the site holds `old` right now (if it already holds your bytes, that's fine too), and
reads it back. Two mods asking for the same site can't both win: the first tag to change a site owns it for the game's
run and anyone else gets `PH_CODE_BUSY`. Write the original bytes back to take your hook out and free the site.

- The bytes must fit in one aligned 8-byte word (so at most 8, e.g. a 5-byte `jmp` at `site` with `site % 8 <= 3`).
  phoned writes that whole word in one go, so a game thread running the site never sees half a jump. Anything else is
  refused (`PH_CODE_BAD`).
- Only the game's own code (`PH_CODE_RANGE` otherwise), never one of phoned's own hook sites (`PH_CODE_BUSY`), and not
  your code block (use `phone_code_write` there).
- Another mod's jump already at the site: pass it as `old`, chain to its target from your code, and put it back when you
  stop.
- A phoned before 0.2.9 says `PH_CODE_OLDHOST` (`phone_host_caps()` has `PH_CAP_HOOKW` from 0.2.9).

Payloads without the phone use `fb_hook_write` from [fbcode.h](../sdk/runtime/fbcode.h), the same way.

### Native calls

```c
uint64_t ret[3];
int st = phone_native(phone_sym("PLAYER_PED_ID"), NULL, 0, ret, PHONE_NATIVE_ANY_TIME);
if (st == PHONE_NATIVE_OK) { uint32_t ped = (uint32_t)ret[0]; ... }
```

`phone_native(fn, args, argc, ret, flags)` runs one of the game's natives (its handler `fn`, up to 16 arguments) on
the game's script thread and gives you its 3 result slots. phoned runs every app's calls one at a time, so apps no
longer write over each other's. It needs FruitBasket 0.2.9 (`PHONE_NATIVE_OLDHOST` before).

It waits for the answer, up to 20 s, so call it from a thread of your own, never from `app_tick` or `app_event`.

- `flags`: `PHONE_NATIVE_ANY_TIME` runs it with the phone put away too. Without it the call waits until the phone is
  out. Add `PHONE_NATIVE_WAIT(s)` to give up sooner, and `PHONE_NATIVE_SCRIPT(id)` to run it only on that script (for
  calls whose effects belong to a script: spawning, claiming)
- It returns `PHONE_NATIVE_OK`, or `_BUSY` (phoned's queue is full), `_TIMEOUT` (not done in time; a call the game
  hadn't started yet is taken back), `_NOGAME` (no game, or it closed during the call), `_OLDHOST`, `_BAD` or
  `_WRONG_GAME` (with `App(game=...)`, the same rule as `phone_game_write`)

Payloads without the phone use `fb_native(fn, args, argc, ret, flags)` from [fbcode.h](../sdk/runtime/fbcode.h).
Writing the native-call block yourself (`FB_NC_*`) still works for this release, but don't: it's going away.

### Game addresses

```c
static uint64_t player_ped_id;
void app_event(int ev) { if (ev == PHONE_EV_GAME) player_ped_id = 0; ... }
// on your thread: if (!player_ped_id && phone_syms_ready()) player_ped_id = phone_sym("PLAYER_PED_ID");
```

FruitBasket keeps one table of game addresses for every app: [sdk/game/01.002.001.txt](../sdk/game/01.002.001.txt).
phoned checks each one against the running game and `phone_sym(name)` gives you the ones that match, or 0. After a
game update, fixing the table in FruitBasket fixes every app that uses it, and an address that no longer matches
gives 0 instead of crashing the game. If one you need is 0, show your Needs screen (`phone_require`). A mod's jump at an
address doesn't count against it: written through [hook sites](#hook-sites), phoned checks the bytes it replaced; a
jump another mod wrote itself (out of the game's code) at the start, phoned checks the bytes after it.

`phone_syms_ready()` is 1 once phoned has checked the running game (a second or so after it starts). Look your names
up then, once per game. Need an address that isn't there? Add it by PR: `python3 sdk/tools/gametable.py add` fills in
its bytes from the game's eboot. Payloads use `fb_sym(pid, name)` from [fbgame.h](../sdk/runtime/fbgame.h).

## Debugging

- Preview a screen on your PC: `python3 sdk/tools/render.py apps/<app>` (add `--debug` to outline every element;
  `--int PhoneNav._widgetHeaderText=0` shows page 0 only, `--int <path>=N` applies an int's Visible / Alpha bindings)
- Host log: `/data/fruitbasket/phoned/phoned.log`. App log: `/data/fruitbasket/apps/<slug>/<slug>.log`
  Each log rolls over at 2 MB. The previous one ends in `.log.1`
- For every UI file load, create an empty `/data/fruitbasket/phoned/logloads` and restart the host. Otherwise you get
  the first eight loads per game, FruitBasket's swaps and failures. Delete the file and restart the host to turn it off
- Chasing a console crash: create an empty `/data/fruitbasket/phoned/logsync` and restart the host. Each log line then
  goes to the drive at once, so the end of the log survives. It writes a lot, so delete the file when you're done
  (a new FruitBasket version deletes it on its first start)
- Lists acting up: create an empty `/data/fruitbasket/phoned/no_rows` and restart the host. Lists are then off, and
  apps with a list show their Needs screen. Delete the file and restart the host to turn them back on
- Stop an app: create the file `/data/fruitbasket/apps/<slug>/stop`. Stop the host: `/data/fruitbasket/phoned/stop`
- Name the UI files the game loaded: `python3 sdk/tools/loadid.py phoned.log`

## Limits

- 8 apps at a time
- 6 ints and 10 texts per app (text 3 belongs to the card app only), each text up to 511 bytes. Long text needs
  several labels: FruitBasket's README page splits a README into sections and pages (`apps/fruitbasket`)
- 96 events per app, 16 pages per single-screen app
- one list per app, up to 32 rows (FruitBasket 0.2.9, see [Lists](#lists))
- ints 4–6, texts 6–9, events past 32, pages past 8 and `ui.PAGE2()` need FruitBasket 0.2.0. The build lists what
  needs it and adds the requirement: on an older FruitBasket the app shows its Needs screen. `phone_page()` is
  ignored there. `phone_host_caps()` says what the host has (`PH_CAP_EXT`)
- 32 bindings per value in a screen (the game overflows past that)
- Elements stay in place at runtime. Images keep their aspect ratio by default. For movement, draw inside the picture.
- one home-screen card
- each of the eight apps can have its own home icon. Other pictures share the borrowed pool
- no entries in the phone's own message list yet. Sound needs FruitBasket 0.2.8 (see [App audio](#app-audio)).
  Game toasts and the keyboard need 0.2.9 (see [Notifications](#notifications), [Text input](#text-input))
- icons reach the home grid 20–30 frames after the game's own (the grid is patched from the script thread)

## Publishing

Run `make release` and attach `build/install-<APP>.elf` to a GitHub release. [Putting your app in the store](store.md)
covers the rest: the one line for FruitBasket-repo, where the store page's text comes from, payloads and hand-made repos.
