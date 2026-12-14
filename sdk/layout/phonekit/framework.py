"""The framework: the app-independent edits of three game UI files, built once into the host (phoned, files.h).

  phone_launcher   + flow state 'app_custom' (hosts the dev app's flow, whose screen the host swaps per app) and the
                   link 'to_app_custom' on the home view
  homescreen_main  + a name label for the focused custom app (text 3 of the shared models, set by the host), shown while
                   a custom app's grid entry has focus (int 3 == 1); Cross on such an entry follows 'to_app_custom'
                   + the card: under the hint widget, for the one app that asks for it (models PhoneCard/PhoneCardUI);
                   Cross on it, or Triangle while no custom entry has focus (int 3 == 2), opens that app
                   + the grid row sized by its content (a fifth row of icons pushes the name label down)
  app_tile         + the icon palette: a disc with one of GLYPHS, picked by the entry's _cellphoneAppId
                   (custom app ids are 0x1000 + glyph * 0x40 + slot, handed out by the host)

All apps share the two models PhoneApp / PhoneAppUI: the host writes the active app's values into them. The card
has its own two (PhoneCard / PhoneCardUI): the card app's values, whatever has focus."""
import copy, os, struct
from .rbftree import parse, serialize, S, STR, AB
from . import ui
from .ui import rect, image, panel, stack, label, meter, marquee, bind_if, bind_text, bind_meter, bool_link, CENTER, FILL, LP, V
from .picture import POOL, key, tile_order
from .edits import Prog
from .game import (joaat, load, original, kid, kids, text, attr, set_text, set_attr, set_bool, set_int, by_id, named, behaviors, beh,
                   drop, insert_before, replace_op, flowop, find, D, F_LAUNCHER, F_HOME, F_TILE, F_SANDBOX, F_SBFLOW)

MODELS = tuple(ui.MODELS)          # ('PhoneApp', 'PhoneAppUI')
CARD_MODELS = ('PhoneCard', 'PhoneCardUI')
CARD_FOCUS = 'PHONE_CARD'          # the card's focus event: CELLPHONE {984750e7, joaat('phone_card')}
# card values (host): ints 0 progress, 1 progress max, 2 the app's glyph + 1 (0 = no card), 3 art + 1 (0 = none)
#                     + CARD_CONTROLS if the app asked for the transport buttons + CARD_PLAYING while bit 0 of its int 2
#                     is set; int 2 also + CARD_HOTKEY while Triangle on the home screen opens the card app
#                     (phone_card_hotkey);
#                     texts 0 title, 1 subtitle, 2 header (the app's name)
CARD_CONTROLS, CARD_PLAYING = 0x200, 0x100   # in int 3
CARD_HOTKEY = 0x100                          # in int 2
CARD_OPEN = 'PHONE_CARD_OPEN'     # Triangle posts it: the host puts the card app's screen in place before the load
# the transport buttons' events: the host sends them to the card app as PH_EV_CARD + 0 (prev), 1 (play/pause), 2 (next)
CARD_EVENTS = ('PHONE_CARD_PREV', 'PHONE_CARD_PLAYPAUSE', 'PHONE_CARD_NEXT')
_CF = [(0, '_widgetHeaderText'), (0, '_widgetSubheaderText'), (1, '_widgetHeaderText'), (1, '_widgetSubheaderText')]
_CT = [(0, '_widgetHeaderRawText'), (0, '_widgetSubheaderRawText'), (1, '_widgetHeaderRawText')]
def CINT(i): m, f = _CF[i]; return '%s.%s' % (CARD_MODELS[m], f)
def CTEXT(i): m, f = _CT[i]; return '%s.%s' % (CARD_MODELS[m], f)
STATE, LINK = 'app_custom', 'to_app_custom'
# pages 1..7: spare game screens, one per page (dev screens, and the 'blocked' / splash screens of the crypto, news,
# vehicle and property apps); the host serves a page for its screen only between its tab's focus and its load
PAGE_SCENES = [None, 'phone/app_sandbox/screens/app_sandbox_another_screen', 'phone/app_texture_display_only/screens/app_texture_display_only_main',
               'phone/app_crypto/screens/app_crypto_blocked', 'phone/app_news/screens/app_news_blocked',
               'phone/app_vehicle_management/screens/app_vehicle_management_blocked', 'phone/app_crypto/screens/app_crypto_splash',
               'phone/app_property_management/screens/app_property_management_splash']
PAGE_LINK, HOME_LINK = ui.PAGE_LINK, ui.HOME_LINK   # pages: to another page / back to page 0 (launcher links)
ID_BASE, ID_STRIDE = 0x1000, 0x40
# app icons: game textures that load in the phone (the first four are verified in game, the rest are the phone's own
# small app icons). Append only: an app's glyph is its index here.
GLYPHS = ['APP_ICON_AI_ASSISTANT_SMALL', 'NOTIFICATION_HEADPHONES', 'audio_play', 'audio_mix_the_vault',
          'APP_ICON_SOCIAL_MEDIA_SMALL', 'APP_ICON_TEXT_MESSENGER_SMALL', 'APP_ICON_PHONE_SMALL', 'APP_ICON_CRYPTO_SMALL',
          'APP_ICON_CAMERA_SMALL', 'APP_ICON_NOTIFICATIONS_SMALL', 'APP_ICON_MAP_SMALL', 'APP_ICON_CONTACTS_SMALL']
NTINT = len(GLYPHS)          # the glyphs above are drawn in the accent color on a dark disc
GLYPHS += [t for t, (w, h, f) in POOL.items() if w == 256]   # icon textures (an app's own icon painted in at runtime,
# picture.py): drawn as they are. Only the 256 x 256 ones: the tile with the 128 x 128 vehicle textures in its palette
# crashed the game while the grid filled (2026-12-08).
ID_MAX = ID_BASE + len(GLYPHS) * ID_STRIDE - 1
ID_TINT_MAX = ID_BASE + NTINT * ID_STRIDE - 1
ACCENT, ICON_BG = 'COLOR_THEME_ACCENT_PRIMARY', 'COLOR_BACKGROUND_XDARK'

def flow_link(key, path):
    """LinkMap item: link `key` -> the flow state at `path` (state IDs, '^' = up one)."""
    from .rbftree import AS
    return S('Item', AS('key', key), S('TargetPath', S('pathElements', *[S('Item', STR(x)) for x in path])))
def loader_state(ident, resources, links, children):
    """A flow state that streams `resources` [(type, name)] in, then follows its 'next' link."""
    from .rbftree import AS
    return S('Item', V('ID', ident),
             ui._typed('State', 'rage__StateResourceLoader', S('Resources', *[ui._typed('Item', ty, V('Name', nm)) for ty, nm in resources])),
             S('LinkMap', *links), S('Children', *children))
HOST = 'MV_Phone.PAN_PhoneContainer.VB_PhoneScaler.PAN_PhoneContent.PAN_PhoneHost'   # where the phone hosts an app's scene
def scene_state(ident, scene, links):
    """A flow state that shows the streamed scene `scene` in the phone."""
    return S('Item', V('ID', ident),
             ui._typed('State', 'StateUIObjectStreamedSceneHost', V('ParentPath', HOST),
                       S('TransitionModule', AB('TryToHideOnSuspended', False)), V('SceneName', scene)),
             S('LinkMap', *links))
SCENE_RES, PREFAB_RES = 'UIObjectSceneStreamingDependencyResource', 'rage__fwuiPrefabStreamingDependencyResource'
SB_MAIN = 'phone/app_sandbox/screens/app_sandbox_main'   # the game's unused dev-app screen: our app screens' slot
SB_ITEM = 'phone/app_sandbox/controls/list_item_labeled_button'

def launcher():
    p = Prog(); home = p.root.by_id('app_homescreen_view'); lm = home.kid('LinkMap'); ch = home.kid('Children')
    lm.append(flow_link(LINK, [STATE]))
    # The app state, in the pattern of the game's payment app (screens opened from a screen are its children; it stays
    # loaded under them; a host of the dev app's own flow lets only exit_app out):
    #   app_custom: loader (list-item prefab, app_sandbox_main) -> main     main: page 0, loaded once per app open
    #   pg_<i> (sibling of main): loader (PAGE_SCENES[i]) -> page_<i>     page i (1..7) has a screen of its own
    # A screen stays cached until the app is left, so each page has its own (a spare game screen: the host serves page
    # i for PAGE_SCENES[i] when page i is about to open) and a cached copy is always the right page. Links: page_link
    # -> PAGE_LINK<i> (to pg_<i>, a sibling of the current page), HOME_LINK -> main, exit_app -> the home screen.
    # (Measured with the load log: a page scene state without a loader above it loads nothing; Cross stalls the flow.
    # A page loader as a child of main loaded and swapped its screen, but the page never showed: Home stayed up.)
    # What didn't work: one shared page screen (came back cached: the old page); pages entered through the home screen
    # (reloaded, but the home screen kept the focus: dead rows); a hosted sandbox flow (only exit_app got out of it).
    # (no AlwaysFocus, as the payment app: on main it kept the hidden Home taking the input under an open page)
    pages = []
    for i in range(1, ui.NPAGES):   # a loader per page (a scene state with no loader above it loads nothing: measured)
        sc = scene_state('page_%d' % i, PAGE_SCENES[i],
                         [flow_link('exit_app', ['^', '^', '^']), flow_link(HOME_LINK, ['^', '^', 'app_sandbox_main'])] +
                         [flow_link('%s%d' % (PAGE_LINK, k), ['^', '^', 'pg_%d' % k]) for k in range(1, ui.NPAGES) if k != i])
        pages.append(loader_state('pg_%d' % i, [(SCENE_RES, PAGE_SCENES[i])], [flow_link('next', ['page_%d' % i])], [sc]))
    m = scene_state('app_sandbox_main', SB_MAIN,
                    [flow_link('exit_app', ['^', '^'])] + [flow_link('%s%d' % (PAGE_LINK, k), ['^', 'pg_%d' % k]) for k in range(1, ui.NPAGES)])
    ns = loader_state(STATE, [(SCENE_RES, SB_MAIN), (PREFAB_RES, SB_ITEM)], [flow_link('next', ['app_sandbox_main'])], [m] + pages)
    ch.append(ns)   # pages are siblings of main: a page replaces Home (as a child it loaded but never showed)
    return p

NAME_H = 64.0     # the home screen's app name pill (the game's is 96 px)
def home(pages=False):
    p = Prog(); t = p.root; scr = t.kid('UIScreen')
    grid = t.named('GRD_HomeScreenContent')
    rows = grid.kid('SpecializedLayoutParams').kid('rows')
    _card(t, grid, rows)
    # the app list (row 4) fills what the other rows leave: shrink the fixed gaps around it (1: above the card, 5: list
    # -> name, 7 + 8: the name, 9: bottom) so a fifth row of icons fits above the name. (An AUTO row 4 measures the wrap
    # panel as 0.) The fixed rows total 88 px; the name pill (64 px, NAME_H) sits in rows 7 + 8 (8 + 56 px), 16 px above
    # the bottom. (Before: the game's 96 px pill centred in 64 px overflowed the screen's bottom edge by 16 px.)
    for r, px in ((1, 4.0), (5, 4.0), (7, 8.0), (8, 56.0), (9, 16.0)):
        row = rows.kid('Item', r); row.kid('type').check_text('SIZING_TYPE_PIXEL'); row.set_double('size', px)
    # the name labels (the game's and ours) over rows 7 + 8: row 6 stays empty, the app list gets its room
    span = t.named('RECT_HomeScreenBG').kid('DependencyLayoutParams').geta('rowSpan').clone(); span.set_raw(struct.pack('<q', 2))
    def to_bottom(g):
        d = g.kid('DependencyLayoutParams'); d.set_int('row', 7); d.append(span.clone())
        g.kid('SpecializedLayoutParams').kid('rows').kid('Item').set_double('minSize', NAME_H)
    # the game shows no name for an app it doesn't know: a copy of GRD_AppName shows the focused custom app's (text 3)
    nm = t.named('GRD_AppName').clone(); nm.kid('Name').set_text('GRD_CustomAppName')
    tx = nm.named('TXT_AppName'); tx.drop('BindingSet', 'Text', 'RawText')
    tx.insert_before('Style', bind_text(ui.NAME())); tx.insert_before('Style', ui.S('RawText', ui.STR(' ')))
    nm.replace_kid('BindingSet', bind_if('Visible', ui.FOCUS(), 1))
    nm.set_bool('Visible', False)
    grid.kid('Children').append(nm)
    to_bottom(t.named('GRD_AppName')); to_bottom(nm)
    # Cross: two Accept hotkeys that are never enabled together - the game's 'select' (LaunchFocusedApp) unless a custom
    # entry has focus, ours (flow link) while one has. (A selectable in the tile, even disabled, takes Accept away.)
    selk = scr.beh('select'); ours = selk.clone(); ours.kid('Name').set_text('customselect')
    ours.replace_op(flowop(LINK))
    scr.behaviors().insert_after(selk, ours)
    lr = scr.kid('BindingSet').kid('LinkRequests')
    lr.append(bool_link('BehaviorSet.Behaviors.customselect.Enabled', ui.FOCUS(), 1))
    lr.append(bool_link('BehaviorSet.Behaviors.select.Enabled', ui.FOCUS(), 1, op='NOT_EQUAL'))
    # Triangle (the free input 'Toggle', shown in the button bar): opens the card app while the host says so (int 3 == 2)
    hk = scr.beh('suggestions').clone(); hk.kid('Name').set_text('customcard')
    seo = hk.kid('ScriptEventOp').clone(); seo.kid('HashParameter').set_text(CARD_OPEN)
    hk.replace_op(flowop(LINK)); hk.insert_before('FlowOp', seo)   # (as the game's: ScriptEventOp, FlowOp)
    hk.kid('Message').set_text('rage__fwuiInputMessageToggle'); hk.kid('HintText').set_text('SM_VIEW')
    hk.set_atype_all('HintVisible', 0x20)
    scr.behaviors().insert(4, hk)
    # on while the card app wants it (CARD_HOTKEY, whatever has focus: the host switches to the card app's screen on
    # CARD_OPEN); the prompt shows the card app's name: RawHintText, the hotkey's raw-text hint (the camera app binds
    # its prompts the same way); HintText is a text key, a name bound there showed no hint at all
    lr.append(bool_link('BehaviorSet.Behaviors.customcard.Enabled', CINT(2), CARD_HOTKEY, op='GREATER_EQUAL'))
    lr.append(bool_link('BehaviorSet.Behaviors.customcard.HintVisible', CINT(2), CARD_HOTKEY, op='GREATER_EQUAL'))
    nm_link = kids(kid(bind_text(CTEXT(2)), 'LinkRequests'), 'Item')[0]; set_text(kid(kid(nm_link, 'MemberPath'), 'Path'), 'BehaviorSet.Behaviors.customcard.RawHintText')
    lr.append(nm_link)
    # the prompt bar shows one hint per input: Cross's is the enabled one's (the other's hint hidden, not greyed)
    lr.append(bool_link('BehaviorSet.Behaviors.customselect.HintVisible', ui.FOCUS(), 1))
    lr.append(bool_link('BehaviorSet.Behaviors.select.HintVisible', ui.FOCUS(), 1, op='NOT_EQUAL'))
    if pages: _pages(t, grid, scr, lr)
    return p

def _palette(name, w, h, path, tint, flags=()):
    """Panel of GLYPHS images (w x h); the one whose index + 1 equals int `path` shows. flags: values the int may also
    carry added (card flags): the image's alpha then comes from a dictionary of index + 1 + each."""
    ims = []
    for g, tex in enumerate(GLYPHS):
        if flags:
            im = image('IMG_%s%d' % (name, g), tex, CENTER(w, h), color=tint or 'COLOR_PURE_WHITE',
                       binding=ui.bind_alpha(path, {g + 1 + f: 100 for f in flags}, default=0))
        else:
            im = image('IMG_%s%d' % (name, g), tex, CENTER(w, h), color=tint or 'COLOR_PURE_WHITE', binding=bind_if('Visible', path, g + 1))
            set_bool(im, 'Visible', False)
        ims.append(im)
    return ims

CTL_B, CTL_GAP = 64, 10        # the card's transport buttons: size, gap
CTL_W = 3 * CTL_B + 2 * CTL_GAP
def _card_controls():
    """|<  play/pause  >| at the right of the card's subtitle line (a row in the card's container, after the card:
    Down from the card reaches it). Shown for an app with card controls; play/pause follows CARD_PLAYING."""
    W = 'COLOR_PURE_WHITE'
    def btn(i, kids_):
        return panel('BTN_CCtl%d' % i, [rect('RECT_CCtlHi', color=ACCENT, radius=CTL_B // 2, lp=FILL(), binding=ui.focus_binding())] + kids_,
                     LP(CTL_B, CTL_B, va='VALIGN_CENTER'), [ui.focusable(), ui.selectable(CARD_EVENTS[i])])
    def skip(back):
        tri = image('IMG_CSkipTri', 'audio_play', CENTER(32, 32), color=W, flip=back)
        bar = rect('RECT_CSkipBar', color=W, radius=3, lp=CENTER(5, 26))
        return stack('STACK_CSkip', [bar, tri] if back else [tri, bar], CENTER(), horizontal=True, padding=0)
    bars = stack('STACK_CPause', [rect('RECT_CPauseBar%d' % k, color=W, radius=3, lp=CENTER(8, 28)) for k in range(2)], CENTER(), horizontal=True, padding=8,
                 binding=bind_if('Visible', CINT(3), CARD_CONTROLS | CARD_PLAYING, op='GREATER_EQUAL'))
    play = image('IMG_CPlay', 'audio_play', CENTER(38, 38, m=(5, 0, 0, 0)), color=W,
                 binding=bind_if('Visible', CINT(3), (CARD_CONTROLS | CARD_PLAYING) - 1, op='LESS_EQUAL'))
    # No set_focus(1) (play/pause first): its constant binding reads a PhoneApp int, and on the first phone open after a
    # send that model registers after the screen has placed its focus, so the binding's first value made setFocus take
    # the screen's focus (Cross on a grid icon then pressed play/pause). Entering the row lands on the button used last.
    row = stack('STACK_CCtl', [btn(0, [skip(True)]), btn(1, [bars, play]), btn(2, [skip(False)])], LP(CTL_W, CTL_B), horizontal=True, padding=CTL_GAP,
                behaviors=[ui.row_nav(restore=True)])
    # right: the hint widget's margin 16 + its content's 32 + the card row's 16; bottom: on the subtitle line
    # (_card_content's PAN_CSubRow, CTL_B tall: over content 6 + row 10 + bar 4 + its margin 2 + padding 2)
    return panel('PAN_CCtl', [row], LP(CTL_W, CTL_B, ha='HALIGN_RIGHT', va='VALIGN_BOTTOM', m=(0, 0, 64, 24)),
                 binding=bind_if('Visible', CINT(3), CARD_CONTROLS, op='GREATER_EQUAL'))

def _card_content():           # art | glyph + NAME / title / subtitle / progress
    A = 112; TW = 752 - 2 * 16 - A - 24   # compact (a fifth row of icons must fit): card inner width 752, padding 16, gap 24
    art = panel('PAN_CArt', [rect('RECT_CArtBg', color='COLOR_GRAY_XDARK', radius=14)] + _palette('CGlyph', 72, 72, CINT(2), ACCENT, flags=(0, CARD_HOTKEY))
                + _palette('CArt', A, A, CINT(3), None, flags=(0, CARD_PLAYING, CARD_CONTROLS, CARD_CONTROLS | CARD_PLAYING)), LP(A, A, ha='HALIGN_LEFT', va='VALIGN_CENTER'))
    # (no small glyph by the name: a second palette on CINT(2) took it to 35 bindings, over the game's 32, a crash when
    # the card's app or Triangle state changed)
    head = label('TXT_CApp', ' ', 'WIDGET_SUBHEADER_TEXT', LP(TW, ha='HALIGN_LEFT'), color=ACCENT, size=26, binding=bind_text(CTEXT(2)))
    title = label('TXT_CTitle', ' ', 'WIDGET_HEADER_TEXT', LP(TW, ha='HALIGN_LEFT'),   # the whole width: the controls are on the line below color='COLOR_PURE_WHITE', size=36,
                  binding=bind_text(CTEXT(0)), behaviors=[marquee()], halign='LEFT')
    sub = label('TXT_CSub', ' ', 'WIDGET_SUBHEADER_TEXT', LP(TW - CTL_W - 12, ha='HALIGN_LEFT', va='VALIGN_CENTER'),   # room for the controls color='COLOR_TEXT_LIGHT_EMPHASIS_MEDIUM', size=30,
                binding=bind_text(CTEXT(1)), behaviors=[marquee()], halign='LEFT')
    sub = panel('PAN_CSubRow', [sub], LP(TW, CTL_B, ha='HALIGN_LEFT'))   # the subtitle line, as tall as the controls beside it (_card_controls)
    bar = meter('METER_CProgress', TW, 4, track='COLOR_PURE_WHITE', track_alpha=0x30, binding=bind_meter(CINT(0), CINT(1)),
                lp=LP(TW, 4, ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(0, 2, 0, 0)))
    info = stack('STACK_CInfo', [head, title, sub, bar], LP(TW, ha='HALIGN_LEFT', va='VALIGN_CENTER'), padding=2)
    return stack('STACK_CRow', [art, info], LP(va='VALIGN_CENTER', m=(16, 10, 16, 10)), horizontal=True, padding=24)

def _card(t, grid, rows):
    """The card: a copy of the game's hint widget (focusable; Cross follows our link; focus posts CARD_FOCUS) in grid
    row 3 (made AUTO), shown while a card app exists."""
    r3 = rows.kid('Item', 3); r3.kid('type').check_text('SIZING_TYPE_PIXEL'); r3.geta('size')
    r3.drop_a('size'); r3.kid('type').set_text('SIZING_TYPE_AUTO')
    cont = t.named('PAN_Widget_Container'); w = t.named('PRE_Hint_Widget').clone()
    w.kid('Name').set_text('PRE_Custom_Card')
    sel = w.beh('selectable'); sel.replace_op(flowop(LINK))
    foc = w.beh('focus'); foc.append(V('HashParameter', CARD_FOCUS))
    w.behaviors().set_kids([w.beh('focusable'), foc, sel])      # no narration or _hintWidget context
    lp = w.kid('LayoutParams'); lm = lp.geta('leftMargin')
    for i, k in enumerate(('topMargin', 'bottomMargin')):
        a = lm.clone(); a.rename(k); a.set_raw(struct.pack('<d', 6.0 if k == 'topMargin' else 0.0)); lp.insert(i, a)
    slp = w.named('STACK_Content').kid('LayoutParams')
    for k in ('topMargin', 'bottomMargin'): slp.set_a_all(k, struct.pack('<d', 6.0))
    ch = w.named('PAN_Container').kid('Children')
    ch.keep_named('RECT_Background'); ch.append(_card_content())
    # navigation only moves between navigable containers: wrap the card like PAN_Widget_Container, visible with a card app
    box = cont.clone(); box.kid('Name').set_text('PAN_Custom_Card'); box.drop('BindingSet')
    # (not hidden by default: a container laid out while hidden keeps a stale rect, and navigation into it breaks)
    box.insert_before('Name', bind_if('Visible', CINT(2), 1, op='GREATER_EQUAL'))
    box.kid('DependencyLayoutParams').set_int('row', 3); box.kid('Children').set_kids([w, _card_controls()])   # (a column: Down -> controls)
    # last: the game's scripts index the grid's children (inserting the card before WPAN_AppList crashed the game as
    # the home screen was built)
    grid.kid('Children').append(box)
    # navigation between the grid's containers: raycast (by position, as the ATM screens do). Without it the card was
    # reachable from the app list only by Down from one icon, and Reminders not at all.
    fl = grid.beh('navigable').kid('NavData').kid('Flags'); fl.check_text('NAV_FLAGS_RESTORE_FOCUS_ON_NAVIGABLE_NAV')
    fl.set_text('NAV_FLAGS_RESTORE_FOCUS_ON_NAVIGABLE_NAV NAV_FLAGS_RAYCAST')
    # the 84 px the card row had: now the app list's top margin
    a = lm.clone(); a.rename('topMargin'); a.set_raw(struct.pack('<d', 16.0))
    t.named('WPAN_AppList').kid('LayoutParams').insert(0, a)

# ---- home screen pages (0.2.9; phoned serves this version of homescreen_main unless phoned/no_pages exists) ----
# Page 1 is the game's own app list (its apps, then as many of ours as fit). Ours past that go to page 2: a copy of the
# list's wrap panel holding PG_SLOTS tiles of our own, each showing the icon phoned puts in its slot. L1 / R1 switch
# (our tab control, on while there is a page 2) and the game's page dots show the page. All values are phoned's, in
# models of their own (never the game's _tabCount / _currentTab):
#   PhoneHome    int 0 the page (0: no page 2, nothing changes; 1, 2: the page shown), int 1 the focus (PG_FOCUS_NONE at
#                rest; after a page change PG_F1 + i / PG_F2 + i: icon i of that page takes the focus)
#   PhoneTiles<k> ints 0, 1: tile 2k, 2k + 1's icon (glyph + 1; 0: an empty slot, hidden); texts 0, 1: their painted
#                icon's name (its texture and dictionary)
# Each tile's focus posts PG_FOCUS_EV[i]: phoned treats it as a grid focus on the app in slot i (name label, Cross).
PG_MODEL = 'PhoneHome'
PG_TILE_MODELS = ['PhoneTiles%d' % k for k in range(4)]
PG_SLOTS = 8
PG_FOCUS_EV = ['PHONE_PG_%d' % i for i in range(PG_SLOTS)]
PG_TAB = 'HOME_TAB'
PG_FOCUS_NONE = 127
PG_DOTS_H = 64.0   # the bottom grid row (16 px without pages) with the page dots in it: lifts the name pill (it runs
                   # ~16 px past its rows) and leaves the dots room under it (28 px: the dot sat under the pill)
PG_F1, PG_F2 = 0, 64   # the focus value after a page change to page 1 / 2 (home_pages.h HP_FOCUS_P1 / _P2): + the icon
PG_P1N = PG_F2 - PG_F1     # (page 1: icons 0..63; page 2: its PG_SLOTS)
GRID_REST, GRID_LIST, GRID_P2 = 0, 4, 9   # (0: RECT_HomeScreenBG) the home grid's children: the game's 7 (WPAN_AppList is 4), the card, our name, page 2
PG_PAINTED = len(GLYPHS) + 1   # a tile's int for an app's painted icon r (after glyph + 1): phoned's NGLYPHS + 1 + r
def PG_PAGE(): return PG_MODEL + '._widgetHeaderText'
def PG_FOCUS(): return PG_MODEL + '._widgetSubheaderText'
def PG_NAME(i): return '%s.%s' % (PG_TILE_MODELS[i // 2], '_widgetHeaderRawText' if i % 2 == 0 else '_widgetSubheaderRawText')   # its painted icon's name
def PG_ICON(i): return '%s.%s' % (PG_TILE_MODELS[i // 2], '_widgetHeaderText' if i % 2 == 0 else '_widgetSubheaderText')

def _pg_tile(i):
    """Page-2 tile i, the size of the game's app tile: focus ring, the icon shown by its int (the GLYPHS of app_tile,
    on alpha: an image in a panel that starts hidden stays blank when shown), hidden while the slot is empty."""
    path = PG_ICON(i)
    def alpha(vals): return ui.bind_alpha(path, {v: 100 for v in vals}, default=0)
    ring = ui.ITEM('UICircle', FILL(), ui.focus_binding(), ui.V('Style', 'APP_TILE_FOCUSED'), ui.V('Name', 'CIRC_PgHighlight%d' % i))
    shadow = image('IMG_PgShadow%d' % i, 'APP_ICON_BACKGROUND_BLUR', FILL(), fill=True)
    disc = rect('RECT_PgDisc%d' % i, color=ICON_BG, radius=64, lp=FILL(m=(8, 8, 8, 8)), binding=alpha(range(1, NTINT + 1)), alpha=0)
    ims = []
    for g, tex in enumerate(GLYPHS):
        im = (image('IMG_PgGlyph%d_%d' % (i, g), tex, CENTER(72, 72), color=ACCENT, binding=alpha([g + 1])) if g < NTINT else
              image('IMG_PgPicture%d_%d' % (i, g), tex, FILL(m=(8, 8, 8, 8)), binding=alpha([g + 1])))
        im[3].append(['A', 'Alpha', 0x10, struct.pack('<q', 0)])   # (before its binding: no icon drawn)
        ims.append(im)
    # an app's own painted icon (page 1's app_tile: tile id ICON_BASE + r): one image whose dictionary and texture
    # (the same name) come from the tile's text, so an icon that came in after this home screen was built still shows
    # (phoned writes the name; an image whose texture didn't exist when it was made stays blank, a new name is looked up)
    im = ui.ITEM('UIImage', FILL(m=(8, 8, 8, 8)), ui._typed('SpecializedLayoutParams', 'rage__fwuiStretchParams'),
                 ui.V('Name', 'IMG_PgHome%d' % i), ['A', 'Alpha', 0x10, struct.pack('<q', 0)])
    b = alpha([PG_PAINTED + r for r in range(len(ICON_NAMES))]); lr = kid(b, 'LinkRequests')
    lr[3].append(ui._link('Texture', PG_NAME(i))); lr[3].append(ui._link('TextureDictionary', PG_NAME(i)))
    im[3].append(b); ims.append(im)
    icon = panel('PAN_PgIcon%d' % i, [shadow, disc] + ims, FILL())
    foc = ui.ITEM('uiFocusedScriptEventBehavior', ui.V('Name', 'focusEvent'), ui.V('EventChannel', 'CELLPHONE'), ui.V('HashParameter', PG_FOCUS_EV[i]))
    return panel('PAN_PgTile%d' % i, [ring, icon], LP(144, 144, ha='HALIGN_LEFT', va='VALIGN_TOP'), [ui.focusable(), foc],
                 binding=bind_if('Visible', path, 1, op='GREATER_EQUAL'))

def _pages(t, grid, scr, lr):
    from .rbftree import AI
    page, focus = PG_PAGE(), PG_FOCUS()
    # page 2: a copy of the app list's wrap panel (same row, margins, spacing, navigation), our tiles in place of the
    # game's list. Last in the grid, after the card: the game's scripts index the grid's children. Not hidden by default
    # (a container laid out while hidden keeps a stale rect): its binding hides it.
    wp = t.named('WPAN_AppList')
    def fmap(m, member='BehaviorSet.Behaviors.setFocus.FocusIndex', default=None):   # setFocus <- the focus value mapped (others pass on)
        return kids(kid(ui.bind_map(member, focus, m, default), 'LinkRequests'), 'Item')[0]
    p2 = wp.clone(); p2.kid('Name').set_text('WPAN_Custom_Page2'); p2.drop('BindingSet')
    p2.behaviors().append(ui.ITEM('uiSetFocusOnNavigableBehavior', ui.V('Name', 'setFocus')))
    p2.insert_before('SpecializedLayoutParams', ui.S('BindingSet', ui.S('LinkRequests', bool_link('Visible', page, 2),
                                                                       fmap({PG_F2 + j: j for j in range(PG_SLOTS)}, default=PG_FOCUS_NONE))))
    p2.append(ui.CHILDREN(*[_pg_tile(i) for i in range(PG_SLOTS)]))
    # (the game's list moves its focus with D-pad through the items it makes; our own tiles need moving by position)
    p2.beh('navigable').append(ui.S('NavData', ui.V('Flags', 'NAV_FLAGS_RAYCAST')))
    grid.kid('Children').append(p2)
    # page 1: the game's list, hidden on page 2; its first icon takes the focus when page 1 comes back
    wp.behaviors().append(ui.ITEM('uiSetFocusOnNavigableBehavior', ui.V('Name', 'setFocus')))
    wlr = wp.kid('BindingSet').kid('LinkRequests')
    wlr.append(bool_link('Visible', page, 1, op='LESS_EQUAL'))
    wlr.append(fmap({PG_F2 + j: PG_FOCUS_NONE for j in range(PG_SLOTS)}))   # (page 1's values pass on: the icon itself)
    # the grid's own setFocus (the game's: its _focusedIndex) also takes the shown page's panel: a page's first icon
    # alone kept the D-pad on the card (hiding the other page gave the card the focus; the grid still pointed there)
    # The game's own value for it (_focusedIndex) is GRID_LIST (4) on every open (-1 closed): page 1 sets the same.
    # Never PG_FOCUS_NONE through: at rest between page changes the grid gets GRID_REST (the background, a value the
    # game sets too), so each page change is still a change (0 -> 4 / 9) and the game's own value never sees 127 (with
    # 127 its Cross opened the card app; without page 1's the list's new items left the D-pad on the card). Not 3, the
    # widgets: a widget it reached stayed lit next to the icons and took Cross (0.2.9 test)
    gm = {PG_F1 + j: GRID_LIST for j in range(PG_P1N)}; gm.update({PG_F2 + j: GRID_P2 for j in range(PG_SLOTS)}); gm[PG_FOCUS_NONE] = GRID_REST
    grid.kid('BindingSet').kid('LinkRequests').append(fmap(gm))
    # the game's page dots, on our page value: shown with a page 2, dot 1 / 2 lit on page 1 / 2 (dots 3..8: never)
    def rebind(link, path, was):
        p_ = link.kid('BindingSetup').kid('Path'); p_.check_text(was); p_.set_text(path)
    # (the game's dots sit in row 8, where our name pill is: moved to row 9, the bottom one, made taller for them, so
    # the pill is right above them. Not the pill into row 6: a name grid in that AUTO row crashed the game as the home
    # screen loaded, 0.2.9 test. Hidden until our page value says so, not all 8 dots while the home screen loads)
    # the game's name label keeps its last game app's name on page 2 (its own _showAppName stays on): see-through there
    an = kids(kid(ui.bind_alpha(page, {2: 0}, default=100), 'LinkRequests'), 'Item')[0]
    t.named('GRD_AppName').kid('BindingSet').kid('LinkRequests').append(an)
    pan = t.named('PAN_PageList'); pan.kid('DependencyLayoutParams').set_int('row', 9); pan.set_bool('Visible', False)
    grid.kid('SpecializedLayoutParams').kid('rows').kid('Item', 9).set_double('size', PG_DOTS_H)
    pl = pan.kid('BindingSet').kid('LinkRequests').kid('Item')
    rebind(pl, page, 'UiHomeScreenApp._tabCount'); pl.kid('Converter').kid('TargetValue').set_int('value', 0)
    for n in range(1, 9):
        pip = t.named('PRE_Pip%d' % n).kid('BindingSet').kid('LinkRequests')
        vis = pip.kid('Item', 0); rebind(vis, page, 'UiHomeScreenApp._tabCount')
        if n == 2: vis.kid('Converter').kid('TargetValue').set_int('value', 0)   # (the game's: _tabCount > 1)
        rebind(pip.kid('Item', 1), page, 'UiHomeScreenApp._currentTab')
    # L1 / R1: a tab control like an app's (the game's own ChangePage stays on its _tabCount); it posts its own hashes
    # for the two keys, with HOME_TAB. On while there is a page 2.
    scr.behaviors().append(ui.ITEM('uiScreenTabControlBehavior', ui.V('Name', 'customtab'),
        ui.S('DataEvent', ['A', 'type', 0x60, struct.pack('<H', 41) + b'rage__fwuiScreenInputScriptEventOperation'],
             ui.V('EventChannel', 'CELLPHONE'), ui.V('HashParameter', PG_TAB)), AI('StartingTab', 0)))
    lr.append(kids(kid(ui.bind_const('BehaviorSet.Behaviors.customtab.TabCount', 2), 'LinkRequests'), 'Item')[0])
    lr.append(bool_link('BehaviorSet.Behaviors.customtab.Enabled', page, 1, op='GREATER_EQUAL'))

# One literal pair per registry slot. These names fit the game's 15-byte inline string including NUL.
ICON_NAMES = ['fruitbasket_%02d' % (i + 1) for i in range(8)]
ICON_BASE = ID_MAX + 1

def tile(owned=False):
    """Icon palette: [id >= ID_BASE: [id <= ID_MAX: disc + [id >= lo(g): [id <= hi(g): glyph g] ...]]]. Bounded on both
    sides: game app ids are hashes compared as int32, and every positive one is >= ID_BASE."""
    prog = Prog()
    glyphs = []
    for g, tex in enumerate(GLYPHS):
        lo = ID_BASE + g * ID_STRIDE
        img = image('IMG_Glyph%d' % g, tex, CENTER(72, 72), color=ACCENT) if g < NTINT else image('IMG_Picture%d' % g, tex, FILL(m=(8, 8, 8, 8)))
        inner = panel('PAN_GlyphHi%d' % g, [img], FILL(), binding=bind_if('Visible', '_cellphoneAppId', lo + ID_STRIDE - 1, op='LESS_EQUAL'))
        outer = panel('PAN_GlyphLo%d' % g, [inner], FILL(), binding=bind_if('Visible', '_cellphoneAppId', lo, op='GREATER_EQUAL'))
        set_bool(outer, 'Visible', False); glyphs.append(outer)
    disc = rect('RECT_Custom_Disc', color=ICON_BG, radius=64, lp=FILL(m=(8, 8, 8, 8)), binding=bind_if('Visible', '_cellphoneAppId', ID_TINT_MAX, op='LESS_EQUAL'))
    hi = panel('PAN_Custom_IconHi', [disc] + glyphs, FILL(), binding=bind_if('Visible', '_cellphoneAppId', ID_MAX, op='LESS_EQUAL'))
    set_bool(hi, 'Visible', False)
    p = panel('PAN_Custom_Icon', [hi], FILL(), binding=bind_if('Visible', '_cellphoneAppId', ID_BASE, op='GREATER_EQUAL'))
    set_bool(p, 'Visible', False)
    prog.root.named('PAN_Icon').kid('Children').append(p)
    if owned:
        for i, name in enumerate(ICON_NAMES):
            img = ui.dictionary_image('IMG_HomeIcon%d' % i, name, name, FILL(m=(8, 8, 8, 8)))
            icon = panel('PAN_HomeIcon%d' % i, [img], FILL(), binding=bind_if('Visible', '_cellphoneAppId', ICON_BASE + i))
            set_bool(icon, 'Visible', False)
            prog.root.named('PAN_Icon').kid('Children').append(icon)
    return prog

TARGETS = [('phone_launcher', launcher, F_LAUNCHER), ('homescreen_main', home, F_HOME), ('app_tile', tile, F_TILE)]

# How the cave finds each file the game loads: a name only that file holds (checked by make check). Page i's needle is
# the element name of PAGE_SCENES[i]'s screen.
NEEDLES = {'phone_launcher': 'app_homescreen_view', 'homescreen_main': 'GRD_HomeScreenContent', 'app_tile': 'CIRC_App_Highlight'}
SB_NEEDLE = 'SCRN_App_Sandbox_Main'
PAGE_NEEDLES = [None, 'SCRN_App_Sandbox_Another_Screen', 'SCRN_Texture_Display_Only_Main', 'SCRN_Crypto_App_Blocked',
                'SCRN_App_News_Blocked', 'SCRN_App_Vehicle_Management_Blocked', 'SCRN_Crypto_App_Splash',
                'SCRN_App_Property_Management_Splash']
EDIT_CAP = 256 << 10      # room for each framework file the host makes (the edited home screen is 77 KB)

def programs():
    """[(name, edit program bytes, needle)]: what the host does to each framework file, from our code alone"""
    ui.MODELS[:] = MODELS
    return [(name, fn(), NEEDLES[name]) for name, fn, _ in TARGETS]

def _cstr(s): return '"%s"' % s.replace('\\', '\\\\').replace('"', '\\"')

def build(out):
    """Write out/files.h for the host: the framework's edit programs and the needles the cave finds files by. Needs no
    game files: the host runs the programs on the console's own files as the game loads them (runtime/edit.c)."""
    assert len(PAGE_NEEDLES) == ui.NPAGES
    L = ['// generated by phonekit.framework.build: edit programs (our own bytes and element names)', '#include <stdint.h>']
    ents = []
    for name, p, needle in programs():
        prog = p.bytes()
        L.append('static const uint8_t PROG_%s[%d] = {%s};' % (name, len(prog), ','.join(str(x) for x in prog)))
        ents.append('{"%s",%s,PROG_%s,%d}' % (name, _cstr(needle), name, len(prog)))
        print('%-18s edit program %6d bytes, found by %s' % (name, len(prog), needle))
    L.append('struct jf { const char *name, *needle; const uint8_t *prog; uint32_t proglen; };')
    L.append('static const struct jf FILES[] = {%s};' % ','.join(ents))
    L.append('#define NFILES %d\n#define EDIT_CAP %du' % (len(ents), EDIT_CAP))
    L.append('#define SB_NEEDLE %s   // app_sandbox_main: the app screens replace it' % _cstr(SB_NEEDLE))
    L.append('static const char *const PAGE_NEEDLE[%d] = {%s};   // page i: its spare game screen (PAGE_SCENES)'
             % (ui.NPAGES, ','.join('0' if n is None else _cstr(n) for n in PAGE_NEEDLES)))
    L.append('#define NPAGES %d   // screens of a multi-screen app\n#define NVPAGES %d   // pages of a single-screen app' % (ui.NPAGES, ui.VPAGES))
    L.append('static const uint32_t PAGE_HASH[NVPAGES] = {%s};   // ui.goto(n) events' % ','.join('0x%08xu' % joaat(('PAGE_%d' % n).lower()) for n in range(ui.VPAGES)))
    L.append('#define PAGE_UP_HASH 0x%08xu   // ui.UP: single-screen apps: back to the last tab' % joaat(ui.UP.lower()))
    L.append('#define NGLYPHS %d' % len(GLYPHS))
    L.append('#define ICON_BASE 0x%xu' % ICON_BASE)
    L.append('static const char *const GLYPH_NAMES[] = {%s};' % ','.join(map(_cstr, GLYPHS)))
    L.append('static const struct { char name[16]; uint64_t key; uint32_t member; } ICONS[] = {%s};' %
             ','.join('{%s,0x%016xull,0x%08xu}' % (_cstr(n), key(n), joaat(n)) for n in ICON_NAMES))
    L.append('static const uint16_t ICON_BLOCKS[] = {%s};' % ','.join(map(str, tile_order(64, 64))))
    prog = tile(owned=True).bytes()
    L.append('static const uint8_t PROG_tile_icons[] = {%s};' % ','.join(map(str, prog)))
    L.append('#define CARD_FOCUS_HASH 0x%08xu' % joaat(CARD_FOCUS.lower()))
    L.append('static const uint32_t CARD_EV_HASH[3] = {%s};   // the card controls (CARD_EVENTS)' % ','.join('0x%08xu' % joaat(e.lower()) for e in CARD_EVENTS))
    L.append('#define CARD_CONTROLS 0x%x\n#define CARD_PLAYING 0x%x\n#define CARD_HOTKEY 0x%x' % (CARD_CONTROLS, CARD_PLAYING, CARD_HOTKEY))
    L.append('#define CARD_OPEN_HASH 0x%08xu' % joaat(CARD_OPEN.lower()))
    prog = home(pages=True).bytes()   # homescreen_main with pages (unless phoned/no_pages)
    L.append('static const uint8_t PROG_home_pages[] = {%s};' % ','.join(map(str, prog)))
    L.append('static const char *const PG_NAMES[%d] = {%s};   // the page models (PhoneHome, PhoneTiles<k>)' % (1 + len(PG_TILE_MODELS), ','.join(map(_cstr, [PG_MODEL] + PG_TILE_MODELS))))
    L.append('static const uint32_t PG_FOCUS_HASH[%d] = {%s};   // page-2 tiles\' focus (PG_FOCUS_EV)' % (PG_SLOTS, ','.join('0x%08xu' % joaat(e.lower()) for e in PG_FOCUS_EV)))
    L.append('#define PG_TAB_HASH 0x%08xu\n#define PG_FOCUS_NONE %d' % (joaat(PG_TAB.lower()), PG_FOCUS_NONE))
    os.makedirs(out, exist_ok=True)
    open(os.path.join(out, 'files.h'), 'w').write('\n'.join(L) + '\n')

def check(out):
    """Maintainers, with the game's UI files (GTA6_UI_DIR): each program runs on its original, each needle is in exactly
    one game file, and no program carries a run of game bytes (tools/audit.py). out/rbf/: the results, to look at
    (game-derived: git-ignored, never share them)."""
    import sys
    from .edits import apply
    from .picture import key
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'tools'))
    import audit
    os.makedirs(os.path.join(out, 'rbf'), exist_ok=True)
    files = {f[:-4]: open(os.path.join(D, f), 'rb').read() for f in os.listdir(D) if f.endswith('.zmt')}
    origs = dict((name, orig) for name, _, orig in TARGETS)
    def unique(needle, want):
        hits = sorted(h for h, b in files.items() if needle.encode('latin1') + b'\0' in b)
        assert hits == [want], '%s is in %s, expected only %s' % (needle, hits, want)
    origs['tile_icons'] = F_TILE; origs['home_pages'] = F_HOME
    for name, p, needle in programs() + [('tile_icons', tile(owned=True), NEEDLES['app_tile']), ('home_pages', home(pages=True), NEEDLES['homescreen_main'])]:
        r = apply(p.bytes(), files[origs[name]]); unique(needle, origs[name])
        open(os.path.join(out, 'rbf', name + '.rbf'), 'wb').write(r)
        from .app import _binding_limit; from .rbftree import parse as _parse
        _binding_limit(_parse(r)[1], name)   # (over 32 to one value: the game crashes when it changes)
        bad = sum(len(audit.check(f, '%s fragment %d' % (name, i), report=True)) for i, f in enumerate(p.frags))   # our subtrees
        assert not bad, '%s: %d run(s) of game bytes in its program' % (name, bad)
        print('%-18s ok: %d -> %d bytes' % (name, len(files[origs[name]]), len(r)))
    unique(SB_NEEDLE, F_SANDBOX)
    for nm, needle in zip(PAGE_SCENES, PAGE_NEEDLES):
        if nm: unique(needle, '%016x' % key(nm))
    print('needles ok')

if __name__ == '__main__':
    import sys
    build(os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else 'build'))
