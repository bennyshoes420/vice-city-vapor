# Pages, tabs and selection

How a multi-page app works, and how to make it feel right with a D-pad.

## One screen, many pages

By default (`App(single=True)`) every page of an app is built into **one** screen. Each page is a set of panels,
shown while the page value (`ui.PAGE()`) is its index. Changing page is a value write: no screen load, no flash.

- Page 0 is `@app.screen`; more with `@app.page(n)`. `about=` adds an About page.
- Pages are indexed densely in file order (`ui.PAGE_MAP`): page 0, then the others by number. `PHONE_EV_PAGE(n)` and
  `phone_page(n)` use that index, so skipping a number shifts the ones after it (`@app.page(6)` with no page 5 is index 5).
- An element that comes out identical on every page (a tab bar, the credits) is kept once and keeps its focus.
  An element shared by some pages (e.g. one list for Apps and Installed) is kept once, shown on those pages. Those
  pages must be a run (1..2, not 1 and 3).
- `single=False`: the old way, one screen file per page, loaded on each change (a visible flash). Use it only if
  the screen can't fit the binding limit below.

## Moving between pages

| input | does |
| --- | --- |
| Cross on `page_link(n)` | page n |
| `selectable(ui.UP)` (a Back button) | the page this one was opened from (its tab) |
| Circle | `parents[page]`, `ui.UP` for "where I came from"; other pages go to page 0; page 0 leaves the app |
| L1 / R1 (`tab_hotkey=<tabs>`) | the tab before / after, wrapping. From a sub-page: the tab it belongs to, then on |

`parents={4: ui.UP}` makes Circle on a details page return to the list it was opened from (Apps or Installed).

The host owns the page value. Your `app.c` gets `PHONE_EV_PAGE(n)` when page n comes on screen; render that page's
values then. `phone_page(n)` asks the host for page n (FruitBasket 0.2.0; only while the app is on screen). Circle then
goes to `parents[n]` as usual.

## The binding limit: 32 per value

The game collects the bindings of a changed value into a 32-entry list on the stack, without a bound check. More
than 32 bindings to one value in a screen overwrites the stack and crashes the game about 5 seconds after that
value changes (in a random place). The build counts them and stops (`MAX_BINDINGS`); multi-page builds warn.

The page value is the one that fills up. The host writes a copy of it, `ui.PAGE2()` (`PhoneExt`), in the same frame;
the build moves the page bindings past 32 to the copy (FruitBasket 0.2.0: the build adds that requirement), so a
screen has 64. Ways to stay under:

- Share elements between pages (same build, same element: one copy, one binding).
- A run of pages from the first or to the last needs one compare; a run in the middle needs two.
- Move per-row states out of `bind_alpha` into text: `~COLOR_PHONE_OS_BLUE~Update~s~` in a right-aligned label
  costs one binding for all rows.

## Hiding pages: Visible, not Alpha

A hidden page is `Visible = false`. At alpha 0 its buttons stayed focusable: the selector sat on an invisible row
of the old page, and Left / Right still went to it. A disabled navigable (`Enabled = false`) kept the focus too.

Elements shared by all pages keep their drawing order: the background and header bar under the pages, the title,
tab bar and credits over them. (Put after the pages, an opaque background covered everything; the content still
took the input.)

## Where the selector lands

On entering a page the selector should be on the **first thing you'd press**, top-left:

| page | selector on |
| --- | --- |
| a tab with a list | its first row |
| a home page | its first highlighted tile (not a banner without a highlight) |
| a details page | the main action (Install / Update / Open) |
| back from a sub-page | the list (ideally the row it was opened from) |

Rules that follow from it:

- Every focusable element has a visible highlight (`focus_binding()`). A focusable without one is a place the
  selector can be without the player seeing it. Make decorative panels non-focusable.
- Don't land on the tab bar after a page change. The player pressed a tab to see its content.
- A page with nothing focusable in its content lands on its header (Back, Refresh).

### How it's done

The SDK finds each page's first highlighted button and puts a `setFocus` (`uiSetFocusOnNavigableBehavior`) on the
navigable it is a direct child of, with `FocusIndex` mapped from `ui.FPAGE()`.

- `setFocus` acts on a **change** of `FocusIndex`, and takes the screen's focus only when its navigable has it or
  nothing has. `NAV_FLAGS_TAKE_NAVIGABLE_FOCUS_ON_FOCUS_HINT` is added where the navigable has NavData.
- Bound to the page value itself, it ran before its page was shown and took nothing (the always-visible tab bar
  did). So the host writes a second value, the focus page (`FPAGE`, PhoneNav's second int), 50 ms after the page
  value, in two steps: 127 (every `setFocus` gets an index past its children) and then the page. The page entered
  always sees a change, even between two pages sharing a list.
- `FocusIndex` counts focusable elements in screen order through nested containers (the game's track list puts
  `setFocus` on the scroll viewer and indexes a row in its stack). Hidden pages' elements don't count.

What didn't work (v0.1): `setFocus` on the page's scroll viewer (Down then skipped rows and Home's link tiles), and
one `setFocus` on the screen's grid (wrong element, or none). Known issue: after the automatic selection, Down from
the first row can jump to the tab bar, because the outer navigables still hold the previous element. Pressing
Down from a selection the player made works.

## Navigation in a page

- `nav(None)` on a column: Up / Down step through it (the game's grouped lists). Adding NavData to it, even only a
  flag, changes how it moves.
- `row_nav()` on a row: Left / Right, wrapping; `restore=True` re-enters on the child used last.
- Header items go in one full-width navigable so Up from anywhere in the content reaches them.
- A lone focusable between navigable groups is skipped: wrap it in its own `nav(None)` stack.
- Two focusable panels in one `nav(None)` column: Down never reaches the second. Give each its own `nav(None)` stack
  (FruitBasket's description and What's New).
- Text panels you want to scroll to need `focusable()`: the page only scrolls as far as the focus. Add a highlight
  rect (`focus_binding()`) when Cross does something there, so players can see it's selectable.
- Seen once on FruitBasket's details page: a fifth group added to the page's column hid it and everything after it.
  Putting the groups in two sub-columns fixed it. The cause isn't known (its README page has six and is fine).
- Focusable elements need names unique on the page (the build checks); the game finds focus targets by name.
- `adjustable(ev)` on a row sends Left / Right to `app.c`, e.g. to page through a long list.
  In a single-screen app, enable it only on its own pages (bind `BehaviorSet.Behaviors.adjust.Enabled` to `FPAGE()`).
  A hidden row the selector left still took Left / Right on every other page, so pairs there couldn't move.
- A multi-line label (`~n~`) whose height comes from its text needs `wrap=True`. Otherwise it keeps one line's height.
