# Putting a payload's menu on the phone

If your payload draws its own menu over the game, the phone can show the same menu. Your payload writes the menu to a
file, and the phone app writes back each change the player makes. Your payload still applies every change itself.

`apps/mvfg` does this for ps5-mvfg's menu. Copy it.

## Your payload: write the menu

Write `/data/<you>/menu/model.txt` whenever a page, a value or a banner changes, and at least every 5 seconds while
running. Write to a temporary file, then rename it over the old one.

One record per line, fields separated by tabs:

```
M  v=1  seq=<n>  ack=<last command applied>  res=<ok|nochange|greyed|hidden|unknown|bad|none>  build=<tag>  open=<0|1>
P  <page>  <title>
R  <page>  <row id>  <flags>  <cur>  <npick>  <label>  <value>|<value>|...
H  <page>  <row id>  <help>
B  <banner, or empty>
```

- `R`: the rows a page shows, in order.
  - `flags` is `-`, or any of: `g` greyed, `n` applies at the next launch, `l` applies live, `a` opens a sub-page,
    `i` info only.
  - `cur` is the index of the current value.
  - `npick` is how many values Left / Right step through.
- In text fields, escape newlines as `\n` and backslashes as `\\`.

## Your payload: apply commands

The app writes `/data/<you>/menu/cmd` the same way, one line:

```
seq=<n>  step  <row id>  <+1|-1>
```

Apply it as if the player pressed Right (`+1`) or Left (`-1`) on that row in your own menu. Then write the model again
with `ack=<n>` and `res=` set to the result.

## The app

1. `cp -r apps/mvfg apps/<yours>`, then set `APP` in the Makefile and `name` / `slug` in `layout.py`.
2. In `app.c`, point `FG` at your folder and set `MV_PAGE` to your page numbers.
3. Delete what is specific to MVFG:
   - `live_line()`, which reads MVFG's logs;
   - the `LOCAL` table and the switch-folder fallback;
   - the style row.

The app treats the menu as live when `model.txt` was written in the last 15 seconds. Otherwise the MVFG app falls back
to its own table; decide what yours shows instead.

Limits: 9 rows per page, 4 pages, row names and values each in one text of up to 511 bytes.
