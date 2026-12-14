# Game access API (plan; phases 1 to 3 are built, 2 and 3 not yet tried on the console)

Apps can draw on the phone, but every app that touches the game itself does it on its own: raw
`kernel_proc_copyout` / `copyin`, hard-coded addresses, and native calls by writing FruitBasket's control block
directly. This plans one supported way to do it, in phases, each safe to ship on its own.

## What apps do today

| | PedSwitcher | FruityMusic | phoned itself |
|---|---|---|---|
| Game memory | `rd` / `wr` over `kernel_proc_copyout` / `copyin` | same, plus one code cave | same |
| Thread safety | none: two threads crashed it and froze the PS5 | [kwrap.c](/home/nick/Projects/FruityMusic/src/radio/kwrap.c): every `kernel_*` call behind one mutex (`-Wl,--wrap`) | single thread |
| Native calls | writes `FB_NC_*` in the control block itself ([pedswap/main.c:87](/home/nick/dev/pedswitcher/pedswap/main.c:87)) | none | writes the same block (`dp_heap`, `gm_*` in [host.c:1627](/home/nick/Projects/FruitBasket/sdk/runtime/host.c:1627)) |
| Game addresses | 25 `#define`s across two files | 75 `#define`s in `game.c` / `passthru.c` / `cover.c` | its own table plus a check of the code at each hook site |
| Game version check | its own `param.json` check (`core.c:100`) | none (a comment only) | `GAME_VERSION`, off for the session if it differs |
| FruitBasket headers | copies in `pedswap/fb/` | copies in `src/radio/fb/` | the originals |

## Problems this fixes

1. **The kernel read/write primitive isn't thread-safe within one process.** FruityMusic found it ("left the player
   stuck in the kernel, unkillable") and fixed it for itself. PedSwitcher hit the same thing last week. Every app
   should have FruityMusic's fix without knowing about it.
2. **The native-call block has no owner.** Each caller checks `FB_NC_REQ` is 0 or 3, then writes the arguments, the
   function and the trigger as separate writes. phoned's own calls (data space, GPU memory) and PedSwitcher's can
   both pass the check and overwrite each other's arguments. It hasn't bitten yet because phoned's calls happen once
   per game run, but a second app making native calls would make it likely.
3. **Addresses live in every app.** A game update breaks every app at once and each needs its own fix and release.
   FruityMusic would write to the wrong places on a new game build instead of turning itself off.
4. **Copied headers drift** from the SDK they came from.

## The API

New calls in [phone.h](/home/nick/Projects/FruitBasket/sdk/runtime/phone.h), with the same calls for plain payloads in
`fbgame.h` (`fb_` instead of `phone_`) so PedSwitcher's `pedswap` and FruityMusic's player can use them too.

### Memory (phase 1: built, see [The game's memory](apps.md#the-games-memory))

```c
int phone_game_read(uint64_t addr, void *buf, uint32_t n);         // 0, or PHONE_GAME_GONE / PHONE_GAME_FAULT
int phone_game_write(uint64_t addr, const void *buf, uint32_t n);  // writable data only, never code
const char *phone_game_version(void);                             // "01.002.001", "" if unreadable
```

- Uses `phone_game_pid()`, so no app looks up the game process itself.
- Every `kernel_*` call in the app goes through one lock: `app.mk` and `payload.mk` link kwrap.c with the
  `--wrap` flags, so code that calls `kernel_proc_copyout` directly is covered too.
- `App(game='01.002.001')` in `layout.py`: on any other game version the app shows its Needs screen ("GTA VI
  1.2.1") and `phone_game_write` (later `phone_native` too) returns `PHONE_GAME_WRONG`, as it does while the version
  can't be read. Reads still work for diagnostics.
- Payloads: [fbgame.h](../sdk/runtime/fbgame.h) has `fb_game_read(pid, ...)`, `fb_game_write` and
  `fb_game_version`; the lock comes from [sdk/kwrap.mk](../sdk/kwrap.mk) plus `kwrap_enable()` at the top of main.
- The game's pid comes from phoned (FruitBasket 0.2 and newer); with an older host the calls return `PHONE_GAME_GONE`.

### Native calls (phase 2: built, see [Native calls](apps.md#native-calls); needs a new phoned: `PH_CAP_NATIVE`)

```c
int phone_native(uint64_t fn, const uint64_t *args, int argc, uint64_t ret[3], unsigned flags);
// flags: PHONE_NATIVE_ANY_TIME (phone closed too, NCREQ 4), else only while the phone is out (NCREQ 1);
//        | PHONE_NATIVE_WAIT(s) (default 20 s) | PHONE_NATIVE_SCRIPT(id) (ANY_TIME on that script only)
// returns 0, or PHONE_NATIVE_BUSY / _TIMEOUT / _NOGAME / _BAD / _OLDHOST / _WRONG_GAME
```

- The app sends one `PH_NATIVE` message. **phoned is the only writer of the control block**: it queues requests
  from every app and its own, runs them one at a time, and answers with the results.
- phoned's loop never waits on a call. Each one is a small state machine (written → taken → done, or withdrawn after
  the timeout), checked every pass, like `dp_heap` does with its 1 s wait today but without blocking.
- `phone_native` blocks the calling thread until the answer (default up to 20 s, what PedSwitcher needs after a
  hot-swap). Call it from a worker thread, not `app_tick`, which keeps ticking meanwhile.
- With an older phoned (no `PH_CAP_NATIVE`) it returns `PHONE_NATIVE_OLDHOST`. The raw block stays documented as
  deprecated for one release so PedSwitcher 0.1.5 keeps working, then phoned stops reading app-written requests.
- Built as planned: payloads get `fb_native` / `fb_native_ex` in `fbcode.h`. Each call uses its own socket, so the
  answer reaches the thread that asked. How the queue behaves: [internals.md](internals.md#native-calls).

### Shared game addresses (phase 3: built, see [Game addresses](apps.md#game-addresses))

```c
uint64_t phone_sym(const char *name);   // address for the running game build, 0 if unknown
```

- One table per game build in the SDK: `sdk/game/01.002.001.txt`, one line per name: address, then 16 bytes the
  code should start with. phoned checks those bytes once per game run, as it already does for its hook sites, and
  drops any name that doesn't match.
- The names are ours (there's no public list of GTA VI natives yet): `PLAYER_PED_ID`, `LOOK_APPLY`,
  `RADIO_OBJECT`... Apps add their own names to the shared file by PR, the way the store's mirrors work.
- After a game update, fixing the table in FruitBasket fixes every app that only uses `phone_sym`. An app missing a
  name shows its Needs screen instead of guessing.
- Built: writable data (most of FruityMusic's) can't be checked where it is, so those lines carry an `@site`, an
  instruction that refers to the address, and phoned checks that instead. phoned writes what matched to
  `/data/fruitbasket/phoned/syms`; `phone_sym` and `phone_syms_ready` (payloads: `fb_sym(pid, name)`, `fbgame.h`) read
  it. The table holds PedSwitcher's 18 natives and 54 of FruityMusic's addresses. Nothing in the code refers to
  three of FruityMusic's directly: the decoder vtable's Read slot and the pad's held word are in as their bases
  (`AUDIO_DECODER_VTABLE` + 0x50, `PAD0` + 0x30), the run flags at `0xE130E64` are left out. Details: [internals.md](internals.md#game-addresses).

## Order of work

1. **Phase 1 (built):** kwrap in `app.mk` (`sdk/kwrap.mk` for payloads), `phone_game_read` / `_write` / `_version`, `App(game=)`.
   Client-only, no phoned change, no console risk beyond normal testing. Then PedSwitcher drops its own `rd` / `wr`
   and its version check, and FruityMusic its kwrap copy and gains a version check.
2. **Phase 2 (built):** `PH_NATIVE` in phoned and `phone_native`. phoned's own native calls move onto the same queue.
   Then PedSwitcher moves to it.
3. **Phase 3 (built):** the address table and `phone_sym`. Then PedSwitcher and FruityMusic move their addresses to it
   (their own releases, not done yet).
4. Then delete the copied headers in both apps: they build against the submodule's `sdk/runtime`.

## Tests

- Host: a fake game (a buffer standing in for its memory and the control block) for `phone_game_*` and a fake NC
  responder for the queue: two apps and phoned calling at once, a call withdrawn on timeout, the game restarting
  mid-call, an older phoned.
  Built: `tests/game_api_test.py`, `tests/native_test.py` (the queue) and `tests/gametable_test.py` (the table).
- Console, in this order: PedSwitcher's copy / reset on the new calls; then PedSwitcher and a test app calling natives
  at the same time while phoned allocates data space; then a game restart mid-call. **One thread at a time reads game
  memory in every test build until phase 1 is in.**

## Open questions

- Whether `kernel_proc_copyout` is safe across *processes* at once. FruityMusic, PedSwitcher and phoned have run
  together for weeks without trouble, so this should be fine, but nothing proves it.
- Whether FruityMusic's code cave (fixed bytes in the code padding) should move to `phone_code_alloc` at the same
  time. It should, since fixed places can collide with other mods; it's a separate change.
- Lists of natives and their arguments only exist as notes in PedSwitcher. Phase 3 is a good time to write them up
  next to the address table.
