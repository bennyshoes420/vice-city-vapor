"""Building blocks for app screens: elements (text, image, rect, panel, stack, meter, button) and data bindings.

Sizes are fwui layout units (the phone screen is about 864 x 1536). Colors and styles are the game's names
(COLOR_*, WIDGET_*); TiledTextureId names are the game's textures (see docs/apps.md for ones that work).

Live values: bind an element property to one of the app's values with INT(i) / TEXT(i) (paths into the app's models;
the app's C code sets them with phone_int / phone_text)."""
import copy, struct
from .rbftree import S, STR, AD, AB, AI
from .game import find, kid, kids, text, set_text, named, set_bool as _set_bool

# ---- live values (paths are resolved against the current app: App() sets MODELS) ----
MODELS = ['PhoneApp', 'PhoneAppUI']   # the host's model names (framework.MODELS), right from import: a path made before
                                      # App() (e.g. STATE = INT(2) at the top of a layout) must not name a placeholder
_FIELDS = [(0, '_widgetHeaderText'), (0, '_widgetSubheaderText'), (1, '_widgetHeaderText')]
_TFIELDS = [(0, '_widgetHeaderRawText'), (0, '_widgetSubheaderRawText'), (1, '_widgetHeaderRawText')]
EXT = set()   # what this build uses that needs a FruitBasket 0.2 host (PH_CAP_EXT): App.build adds its requirement
_XINT = ['PhoneExt._widgetSubheaderText', 'PhoneExt2._widgetHeaderText', 'PhoneExt2._widgetSubheaderText']   # ints 4..6 (host slots 11..13)
_XTEXT = ['PhoneExt._widgetHeaderRawText', 'PhoneExt._widgetSubheaderRawText', 'PhoneExt2._widgetHeaderRawText', 'PhoneExt2._widgetSubheaderRawText']   # texts 6..9
NINTS, NTEXTS = 7, 10
def INT(i):                     # app ints 0..2 in the app's models; 3 = NAV2(); 4..6 in PhoneExt / PhoneExt2 (0.2 hosts)
    assert 0 <= i < NINTS and i != 3, 'INT(%d): ints 0..2 and 4..6 (3 is NAV2())' % i
    if i >= 4: EXT.add('int %d' % i); return _XINT[i - 4]
    m, f = _FIELDS[i]; return '%s.%s' % (MODELS[m], f)
def TEXT(i):                    # app texts 0..2 in the app's models; 3 in the card UI model's spare subheader (host slot 7)
    assert 0 <= i < NTEXTS, 'TEXT(%d): texts 0..%d' % (i, NTEXTS - 1)
    if i == 3: return 'PhoneCardUI._widgetSubheaderRawText'   # (framework.CARD_MODELS[1])
    if i in (4, 5): return 'PhoneNav._widget%sRawText' % ('Header' if i == 4 else 'Subheader')   # (host slots 8, 9)
    if i >= 6: EXT.add('text %d' % i); return _XTEXT[i - 6]   # (host slots 10..13)
    m, f = _TFIELDS[i]; return '%s.%s' % (MODELS[m], f)
def NAME(): return '%s._widgetSubheaderRawText' % MODELS[1]   # the focused app's name (runtime)
def PAGE(): return 'PhoneNav._widgetHeaderText'    # the active app's page index (single-screen apps: the host sets it)
def PAGE2(): return 'PhoneExt._widgetHeaderText'    # the page again (0.2 hosts): the build moves PAGE() bindings past 32 here
def NAV2(): return 'PhoneNav._widgetSubheaderText'   # a spare int of the active app (phone_int(PHONE_NAV2, v)): multi-page apps only
def FPAGE(): return 'PhoneNav._widgetSubheaderText'  # single-screen apps: the page again, written by the host once it's shown (focus)
def FOCUS(): return '%s._widgetSubheaderText' % MODELS[1]   # 1 while the app's grid entry has focus (runtime)

# ---- events: every button's event is collected (App writes them to app_gen.h as EV_<NAME>) ----
EVENTS = []
def event(name):
    assert name.replace('_', '').isalnum() and name.upper() == name, 'event names are UPPER_SNAKE: %r' % name
    if name not in EVENTS: EVENTS.append(name)
    return name
LINKS = []
def link(url):
    """An event that opens url in the PS5's web browser (e.g. selectable(link('https://x.com/me'))): the SDK's
    client opens it, then hands the event to app_event() as EV_LINK<n> like any other."""
    if url not in LINKS: LINKS.append(url)
    return event('LINK%d' % LINKS.index(url))

# ---- layout ----
def V(name, s): return S(name, STR(s))
def LP(w=None, h=None, ha='HALIGN_STRETCH', va='VALIGN_TOP', m=None):
    """LayoutParams: fixed width/height (None = sized by content), alignment, margins m = (left, top, right, bottom)."""
    a = []
    if m: a += [AD(k, float(v)) for k, v in zip(('leftMargin', 'topMargin', 'rightMargin', 'bottomMargin'), m) if v]
    if w is not None: a.append(AD('width', float(w)))
    if h is not None: a.append(AD('height', float(h)))
    return S('LayoutParams', *a, V('widthContentMode', 'CONTENT_MODE_RAW' if w is not None else 'CONTENT_MODE_AUTO'),
             V('heightContentMode', 'CONTENT_MODE_RAW' if h is not None else 'CONTENT_MODE_AUTO'),
             V('horizontalAlignment', ha), V('verticalAlignment', va))
def CENTER(w=None, h=None, m=None): return LP(w, h, ha='HALIGN_CENTER', va='VALIGN_CENTER', m=m)
def FILL(m=None): return LP(va='VALIGN_STRETCH', m=m)
def ITEM(typ, *kids_): return S('Item', ['A', 'type', 0x60, struct.pack('<H', len(typ)) + typ.encode()], *kids_)
def CHILDREN(*items): return S('Children', *items)
def _typed(name, typ, *k): return ['S', name, b'\0\0\0\0\x01\0', [['A', 'type', 0x60, struct.pack('<H', len(typ)) + typ.encode()]] + list(k)]
def _behaviors(b): return [S('BehaviorSet', S('Behaviors', *b))] if b else []

# ---- elements ----
def rect(name, color=None, radius=None, lp=None, style=None, binding=None, alpha=None):
    """Filled rectangle (rounded with radius); alpha 0..100 (default opaque)."""
    k = [lp or FILL()] + ([binding] if binding else []) + ([V('Style', style)] if style else []) + [V('Name', name)]
    if color: k.append(V('Color', color))
    if alpha is not None: k.append(['A', 'Alpha', 0x10, struct.pack('<q', alpha)])
    if radius: k.append(S('RadiusProperties', AD('RadiusX', float(radius)), AD('RadiusY', float(radius))))
    return ITEM('UIRectangle', *k)
def label(name, raw=' ', style='WIDGET_SUBHEADER_TEXT', lp=None, color=None, size=None, binding=None, behaviors=None, halign=None,
          wrap=False, ellipsis=False, fit=False, rich=False):
    """Text. raw = the literal text (also what shows until a binding delivers a value); size = point size.
    wrap: word-wrap at the label's width (ParagraphStyle MULTILINE; give the label room for the lines);
    ellipsis: a line too long for the width ends in "..." instead of being clipped (TruncationType ELLIPSIS);
    fit: the text shrinks until it fits the label (AutoSize SHRINK_TO_FIT_TEXTFIELD); rich: the text's codes apply
    (IsRichText): ~COLOR_<name>~ colors what follows, ~s~ back to the label's color, ~INPUT_<name>~ a button glyph. Labels with "~n~" line breaks
    and none of these keep the game's default (SINGLELINE, clipped)."""
    if (wrap or ellipsis or fit) and lp is not None and halign is None:
        # these act at the label's width: a left / right / centred label is only as wide as its text (never too long,
        # just clipped by its parent), so stretch it and align the text inside instead
        ha = next((c for c in lp[3] if c[1] == 'horizontalAlignment'), None)
        if ha is not None and text(ha) in ('HALIGN_LEFT', 'HALIGN_RIGHT', 'HALIGN_CENTER') and not any(c[1] == 'width' for c in lp[3]):
            halign = text(ha)[7:]; set_text(ha, 'HALIGN_STRETCH')
    k = [lp or LP()] + _behaviors(behaviors) + ([binding] if binding else []) + [S('RawText', STR(raw.encode('utf-8').decode('latin1'))), V('Style', style), V('Name', name)]
    if halign: k.append(V('HAlign', halign))
    if wrap: k.append(V('ParagraphStyle', 'MULTILINE'))
    if ellipsis: k.append(V('TruncationType', 'ELLIPSIS'))
    if fit: k.append(V('AutoSize', 'SHRINK_TO_FIT_TEXTFIELD'))
    if rich: k.append(AB('IsRichText', True))
    if color: k.append(V('Color', color))
    if size: k.append(['A', 'PointSize', 0x10, struct.pack('<q', size)])
    return ITEM('UIText', *k)
HOME_ICON = 'fruitbasket_xx'   # phoned resolves this pair to the app's registry slot
def image(name, tex, lp, color=None, flip=False, binding=None, fill=False):
    """Game texture `tex` in lp, kept in proportion (color tints it; white = as is). fill=True: stretched to lp's
    whole box, any shape (Stretch FILL, as the game's own backgrounds)."""
    k = [lp] + ([binding] if binding else []) + [_typed('SpecializedLayoutParams', 'rage__fwuiStretchParams', *([V('Stretch', 'FILL')] if fill else [])), V('Name', name)] + ([V('Color', color)] if color else [])
    if flip: k.append(['A', 'FlipHorizontal', 0x20, b''])
    if tex == HOME_ICON:
        return ITEM('UIImage', *k, V('TextureDictionary', tex), V('Texture', tex))
    return ITEM('UIImage', *k, V('TiledTextureId', tex))
def dictionary_image(name, dictionary, texture, lp):
    """A UIImage for a named member of a loaded texture dictionary."""
    return ITEM('UIImage', lp, _typed('SpecializedLayoutParams', 'rage__fwuiStretchParams'), V('Name', name),
                V('TextureDictionary', dictionary), V('Texture', texture))
def panel(name, children, lp=None, behaviors=None, binding=None):
    """Children stacked on top of each other (later = in front)."""
    return ITEM('rage__fwuiPanel', lp or LP(), *_behaviors(behaviors), *([binding] if binding else []), V('Name', name), CHILDREN(*children))
def stack(name, children, lp=None, horizontal=False, padding=16, behaviors=None, binding=None):
    """Children in a column (or a row), `padding` apart."""
    sp = [AD('padding', float(padding))] + ([V('orientation', 'PANEL_ORIENT_HORIZONTAL')] if horizontal else [])
    return ITEM('rage__fwuiStackPanel', lp or LP(), *_behaviors(behaviors), _typed('SpecializedLayoutParams', 'rage__StackPanelParams', *sp),
                *([binding] if binding else []), V('Name', name), CHILDREN(*children))
def meter(name, w, h=12, color='COLOR_THEME_ACCENT_PRIMARY', track='COLOR_GRAY_MID', track_alpha=0x40, binding=None, lp=None):
    """Progress bar (Value / Maximum; bind them with meter_binding)."""
    fill = lambda c, a=None: S('FillProperties' if a is None else 'TrackProperties',
                               _typed('FillParameters', 'rage__fwuiSolidColorParameters', V('Color', c), *([['A', 'Alpha', 0x10, struct.pack('<q', a)]] if a is not None else [])))
    return ITEM('UIMeter', lp or CENTER(w, h), V('Name', name), fill(color), fill(track, track_alpha),
                AD('StrokeThickness', 60.0), AD('Value', 0.0), *([binding] if binding else []))
def marquee():
    """Behavior: scroll text that is wider than its element (the game's timings)."""
    return ITEM('uiTextAutoscrollBehavior', V('Name', 'marquee'), V('InitialWaitTime', 'MARQUEE_INITIAL_WAIT_TIME'),
                V('ReverseWaitTime', 'MARQUEE_REVERSE_WAIT_TIME'), V('AccelerationTime', 'MARQUEE_ACCELERATION_TIME'),
                V('DecelerationTime', 'MARQUEE_DECELERATION_TIME'))
def nav(flags='NAV_FLAGS_RAYCAST'):
    """Behavior: a navigable container. flags=None: no NavData at all (the game's grouped lists: a column of rows,
    Up / Down step through it; NAV_FLAGS_NONE is not the same); RAYCAST = by position (only reaches navigables and
    direct focusables)."""
    return ITEM('uiScreenNavigationBehavior', V('Name', 'navigable'), *([S('NavData', V('Flags', flags))] if flags else []))
def row_nav(restore=False):
    """Behavior for a horizontal stack of buttons: Left/Right move between them (wrapping). restore=True: entering the
    row from outside lands on the child that had focus last (or the one set_focus() names) instead of the first."""
    return ITEM('uiScreenNavigationBehavior', V('Name', 'navigable'),
                S('NavData', V('Flags', 'NAV_FLAGS_WRAPPING_X' + (' NAV_FLAGS_RESTORE_FOCUS_ON_NAVIGABLE_NAV' if restore else ''))))
def set_focus(index):
    """(behavior, binding) for a navigable container: its focused child is child `index` (the game's
    uiSetFocusOnNavigableBehavior, FocusIndex bound to a constant). Pass the behavior with the container's navigable and
    the binding as its binding."""
    return ITEM('uiSetFocusOnNavigableBehavior', V('Name', 'setFocus')), bind_const('BehaviorSet.Behaviors.setFocus.FocusIndex', index)

def follow_page(pages, default=None):
    """(behavior, binding) for a navigable: its focused child follows PAGE() ({page: child}). A change of the index takes
    the screen's focus when the navigable has it or nothing has (a hidden page's navigable, disabled, drops it): L1 / R1
    move a tab row's selector, a page entered gets its first button."""
    return ITEM('uiSetFocusOnNavigableBehavior', V('Name', 'setFocus')), bind_map('BehaviorSet.Behaviors.setFocus.FocusIndex', PAGE(), pages, default)

TAKE = 'NAV_FLAGS_TAKE_NAVIGABLE_FOCUS_ON_FOCUS_HINT'
def take_flag(navigable):
    """Give a navigable behavior (nav(), row_nav(), ...) the flag that lets its setFocus take the screen's focus from
    wherever it is (without it, setFocus only moves the focus inside the navigable while it has it)."""
    nd = kids(navigable, 'NavData')
    if not nd: navigable[3].append(S('NavData', V('Flags', TAKE))); return navigable
    f = kids(nd[0], 'Flags')
    if not f: nd[0][3].append(V('Flags', TAKE))
    elif TAKE not in text(f[0]): set_text(f[0], text(f[0]) + ' ' + TAKE)
    return navigable
def focus_on_enter(pages, index=0, none=63):
    """(behavior, BindingSet) for a navigable with take_flag(): on entering one of `pages` the selector goes to its
    direct child `index` (a focusable one). setFocus acts on a change of FocusIndex: the host writes FPAGE twice on every
    page change, first FPAGE_NONE (every setFocus: `none`, past the children: nothing to take), then the page (so the
    page entered always sees a change, also between two pages sharing an element)."""
    m = bind_map('BehaviorSet.Behaviors.setFocus.FocusIndex', FPAGE(), {p: index for p in pages}, none)
    return ITEM('uiSetFocusOnNavigableBehavior', V('Name', 'setFocus')), m

def focus_binding():
    """BindingSet: Visible <- the parent's focusable.Focused (a focus ring)."""
    return S('BindingSet', S('LinkRequests', _link('Visible', '^.^.BehaviorSet.Behaviors.focusable.Focused', True)))
def button(ev, text_, w, h, bg='COLOR_GRAY_XDARK', fg='COLOR_WHITE', size=None, content=None, radius=None,
           enabled=None, off_fg='COLOR_GRAY_MID', off_selectable=False):
    """Focusable button: Cross posts CELLPHONE script event `ev` (-> app_event(EV_<ev>) in C).
    content replaces the text label (e.g. an image); radius defaults to a pill/circle.
    enabled: an int path (on while it's 1), (path, value) or (path, value, op): while it's off the text is off_fg and
    Cross does nothing (off_selectable=True: it's only grayed, Cross still posts ev)."""
    r = h // 2 if radius is None else radius
    sel = ITEM('uiScreenSelectableBehavior', V('Name', 'selectable'), V('Flags', 'OP_TRIGGER_FLAGS_ON_SELECT'),
               S('ScriptEventOp', V('EventChannel', 'CELLPHONE'), V('HashParameter', event(ev))),
               V('HintText', 'IB_SELECT'), V('Message', 'rage__fwuiInputMessageAccept'))
    foc = ITEM('uiScreenFocusableBehavior', V('Name', 'focusable'))
    ring = rect('RECT_Focus', style='WIDGET_FOCUS_ADORNMENT', radius=r, binding=focus_binding())
    if content is not None: face = [content]
    elif enabled is None: face = [label('TXT_Label', text_, 'WIDGET_HEADER_TEXT', CENTER(), color=fg, size=size)]
    else: face = [label('TXT_Label', text_, 'WIDGET_HEADER_TEXT', CENTER(), color=fg, size=size, binding=shown_if(enabled)),
                  label('TXT_LabelOff', text_, 'WIDGET_HEADER_TEXT', CENTER(), color=off_fg, size=size, binding=shown_if(enabled, off=True))]
    inner = panel('PAN_Inner', [rect('RECT_Bg', color=bg, radius=max(r - 8, 0))] + face, FILL(m=(8, 8, 8, 8)))
    return panel('BTN_' + ev, [ring, inner], CENTER(w, h), [foc, sel], binding=enabled_if(enabled) if enabled is not None and not off_selectable else None)

# ---- bindings (element property <- a value) ----
def _link(member, path, local=False, *extra):
    """LinkRequests item: element member <- path (absolute 'Model.field', or local to the element's data)."""
    return S('Item', S('MemberPath', V('PathType', 'PATH_LOCAL'), V('Path', member)),
             S('BindingSetup', V('PathType', 'PATH_LOCAL' if local else 'PATH_ABSOLUTE'), V('Path', path)), *extra)
def bind(member, path, time=False):
    """BindingSet: member <- path (e.g. bind('RawText', TEXT(0))). time=True: an int of milliseconds shown as m:ss."""
    conv = [_typed('Converter', 'rage__fwuiTimeStringValueConversion', AB('FullMilliseconds', False), AB('PrimaryUnitLeadingZero', True))] if time else []
    return S('BindingSet', S('LinkRequests', _link(member, path, False, *conv)))
def bind_text(path): return bind('RawText', path)
def bind_const(member, value):
    """BindingSet: member <- the int `value` (a model int through a dictionary conversion whose default applies to
    every input)."""
    b = bind(member, INT(0)); it = kids(kid(b, 'LinkRequests'), 'Item')[0]
    it[3].append(_typed('Converter', 'rage__fwuiIntIntDictionaryConversion', AB('ApplyDefault', True), AI('Default', value), S('Dictionary')))
    return b
def bind_alpha(path, alphas, default=None):
    """BindingSet: Alpha (0..100) <- int path mapped through {value: alpha} (e.g. {0: 0, 1: 100}: shown while 1).
    default: the alpha of every other value (else they pass through as they are)."""
    return bind_map('Alpha', path, alphas, default)
def bind_map(member, path, values, default=None):
    """BindingSet: int member <- int path mapped through {value: value}; default: every other value's."""
    alphas = values
    b = bind(member, path); it = kids(kid(b, 'LinkRequests'), 'Item')[0]
    def ent(k, v): return ['S', 'Item', b'\0\0\0\0\x02\0', [['A', 'key', 0x60, struct.pack('<H', len(str(k))) + str(k).encode()], ['A', 'value', 0x10, struct.pack('<q', v)]]]
    dflt = [AB('ApplyDefault', True), AI('Default', default)] if default is not None else []
    it[3].append(_typed('Converter', 'rage__fwuiIntIntDictionaryConversion', *dflt, ['S', 'Dictionary', b'\0' * 6, [ent(k, v) for k, v in alphas.items()]]))
    return b
def shown_on(name, path, values, make):
    """Elements shown only while int `path` is one of `values`: one copy of make() per run of consecutive values, each
    in panels that test the run's bounds with Visible (an AND of two compares). Hidden elements take no input or
    layout cost; bind_alpha(path, {v: 100}, default=0) does the same with one element (and can fade: any alpha).
    Not for texture images: one in a panel that starts hidden stays blank when shown (use bind_alpha)."""
    vs, runs = sorted(set(values)), []
    for v in vs:
        if runs and v == runs[-1][1] + 1: runs[-1][1] = v
        else: runs.append([v, v])
    out = []
    for k, (lo, hi) in enumerate(runs):
        if lo == hi: p = panel('PAN_%s%d' % (name, k), [make()], FILL(), binding=bind_if('Visible', path, lo))
        else:
            inner = panel('PAN_%s%dh' % (name, k), [make()], FILL(), binding=bind_if('Visible', path, hi, op='LESS_EQUAL'))
            p = panel('PAN_%s%d' % (name, k), [inner], FILL(), binding=bind_if('Visible', path, lo, op='GREATER_EQUAL'))
        _set_bool(p, 'Visible', False); out.append(p)
    return out
def merge(*sets):
    """One BindingSet with the link requests of several (e.g. focus_binding() and bind_alpha(...) on one element)."""
    items = [it for b in sets if b for it in kid(b, 'LinkRequests')[3]]
    return S('BindingSet', S('LinkRequests', *items))
def bind_meter(value_path, max_path):
    """BindingSet for a meter: Value <- int value_path, Maximum <- int max_path."""
    b = bind('Value', value_path); lr = kid(b, 'LinkRequests')
    it2 = copy.deepcopy(kids(lr, 'Item')[0]); set_text(kid(kid(it2, 'MemberPath'), 'Path'), 'Maximum')
    set_text(kid(kid(it2, 'BindingSetup'), 'Path'), max_path); lr[3].append(it2)
    return b
def bool_link(member, path, value, op=None):
    """LinkRequests item: member <- (path OP value), an int compare (EQUAL by default; NOT_EQUAL, GREATER, ...).
    A path with a '.' is absolute (Model.field), otherwise local to the element's data (e.g. a tile's _cellphoneAppId)."""
    return S('Item', S('MemberPath', V('PathType', 'PATH_LOCAL'), V('Path', member)),
             S('BindingSetup', *([V('PathType', 'PATH_ABSOLUTE')] if '.' in path else []), V('Path', path)),
             _typed('Converter', 'rage__fwuiBoolValueConversion',
                    _typed('TargetValue', 'rage__fwuiValueInt', ['A', 'value', 0x10, struct.pack('<q', value)]), *([V('Operator', op)] if op else [])))
def bind_if(member, path, value, op=None):
    """BindingSet: bool member (e.g. 'Visible') <- (int path OP value)."""
    return S('BindingSet', S('LinkRequests', bool_link(member, path, value, op)))
_NOT = {None: 'NOT_EQUAL', 'NOT_EQUAL': None, 'GREATER': 'LESS_EQUAL', 'LESS_EQUAL': 'GREATER', 'LESS': 'GREATER_EQUAL', 'GREATER_EQUAL': 'LESS'}
def on_if(enabled):
    """(path, value, op) of an enabled= argument: a path (on while it's 1), (path, value) or (path, value, op)."""
    if isinstance(enabled, str): return enabled, 1, None
    path, value, op = (tuple(enabled) + (None,))[:3]
    assert op in _NOT, 'enabled=: op %r (EQUAL is None; NOT_EQUAL, GREATER, GREATER_EQUAL, LESS, LESS_EQUAL)' % (op,)
    return path, value, op
def shown_if(enabled, off=False):
    """BindingSet: Visible while enabled= is on (off=True: while it's off). E.g. a normal and a gray copy of a label."""
    path, value, op = on_if(enabled)
    return bind_if('Visible', path, value, _NOT[op] if off else op)
def enabled_if(enabled):
    """BindingSet for an element with a selectable behavior: while enabled= is off, Cross does nothing and the prompt
    bar hides its hint (the game's own selectable.Enabled / HintVisible). Gray it yourself; button(enabled=),
    look.cell(enabled=) and look.bar_button(enabled=) do both."""
    path, value, op = on_if(enabled)
    return S('BindingSet', S('LinkRequests', bool_link('BehaviorSet.Behaviors.selectable.Enabled', path, value, op),
                             bool_link('BehaviorSet.Behaviors.selectable.HintVisible', path, value, op)))

# ---- pages: an app has up to 8 screens (page 0 = @app.screen, more with @app.page(n); ui.ABOUT = the About page) ----
# Each page is its own screen file. page_link(n) on an element: focusing it posts PAGE_<n> (the host then puts page n's
# file in place), Cross follows the launcher link (framework PAGE_LINK) to page n's loader, a sibling of page 0.
NPAGES, ABOUT = 8, 7
VPAGES = 16        # single-screen apps: pages 0..15 (8 and up need a 0.2 host: App.build adds its requirement)
PAGE_LINK, HOME_LINK = 'app_page_', 'app_home'   # launcher links: to page <i> (PAGE_LINK + i), to page 0
UP = 'PAGE_UP'     # App(parents={page: UP}): Circle goes back to the tab the page was opened from (single screen)
SINGLE = False     # App(single=True) while it builds: page_link posts PAGE_<n> on Cross, no loads
PAGE_MAP = {}      # page number -> index in the app's screen files (App.build sets it; the host's PAGE_<i> is the index)
def goto(n):
    """Hash parameter of the host's 'next screen = page n' focus event."""
    assert 0 <= n < VPAGES; i = PAGE_MAP.get(n, n)
    if i >= NPAGES: EXT.add('page %d' % n)
    return 'PAGE_%d' % i
def selectable(hash_param):
    """Behavior: Cross posts CELLPHONE script event hash_param (an app event name via event())."""
    return ITEM('uiScreenSelectableBehavior', V('Name', 'selectable'), V('Flags', 'OP_TRIGGER_FLAGS_ON_SELECT'),
                S('ScriptEventOp', V('EventChannel', 'CELLPHONE'), V('HashParameter', hash_param)),
                V('HintText', 'IB_SELECT'), V('Message', 'rage__fwuiInputMessageAccept'))
def focusable(): return ITEM('uiScreenFocusableBehavior', V('Name', 'focusable'))
def adjustable(hash_param):
    """Behavior: D-pad Left / Right on the focused element post CELLPHONE script event hash_param (the game's
    uiScreenAdjustableEventBehavior: the phone's input context turns Left / Right into DataAdjustableHorizontal -1 / +1,
    without taking the navigation). The host gives the app event i for Right and PHONE_EV_LEFT | i for Left."""
    return ITEM('uiScreenAdjustableEventBehavior', V('Name', 'adjust'), V('Flags', 'OP_TRIGGER_FLAGS_ON_SELECT'),
                S('ScriptEventOp', V('EventChannel', 'CELLPHONE'), V('HashParameter', hash_param)), V('HintText', 'IB_ADJUST'))
def switch(name, on, lp=None, on_color='COLOR_THEME_ACCENT_PRIMARY', off_color='COLOR_GRAY_MID', w=96, h=56):
    """An on/off switch (as the phone's settings toggle: a pill, a white knob at the right while on). on(): a fresh
    alpha binding, 100 while on and 0 while off (e.g. lambda: bind_alpha(INT(2), {1: 100}, default=0)); every part
    is always in the tree and fades by alpha (no hidden panels: their textures and layout stay valid)."""
    def off(): b = on(); _invert_alpha(b); return b
    k = h - 8
    def knob(right, b): return rect('RECT_%sKnob%s' % (name, 'On' if right else 'Off'), color='COLOR_PURE_WHITE', radius=k // 2, binding=b,
                                     lp=LP(k, k, ha='HALIGN_RIGHT' if right else 'HALIGN_LEFT', va='VALIGN_CENTER', m=(0, 0, 4, 0) if right else (4, 0, 0, 0)))
    return panel('PAN_%s' % name, [rect('RECT_%sOff' % name, color=off_color, radius=h // 2, binding=off()),
                                   rect('RECT_%sOn' % name, color=on_color, radius=h // 2, binding=on()),
                                   knob(False, off()), knob(True, on())], lp or LP(w, h, ha='HALIGN_RIGHT', va='VALIGN_CENTER', m=(0, 0, 24, 0)))
def _round_key(name, glyph, d, bg, accent, lp):
    """A round key (a circle with a glyph) that turns `accent` while its row has focus: the visible - / + of a row."""
    return panel('PAN_%s' % name, [rect('RECT_%sBg' % name, color=bg, radius=d // 2, lp=FILL()),
                                   rect('RECT_%sHi' % name, color=accent, radius=d // 2, lp=FILL(), binding=focus_binding()),
                                   label('TXT_%s' % name, glyph, 'WIDGET_HEADER_TEXT', CENTER(), color='COLOR_PURE_WHITE', size=d * 3 // 4)], lp)
def stepper(name, ev, title=None, text=' ', binding=None, w=640, h=88, vw=240, size=34, minus='\u2212', plus='+',
            color='COLOR_PURE_WHITE', value_color='COLOR_PURE_WHITE', bg='COLOR_GRAY_XDARK', key='COLOR_GRAY_MID',
            accent='COLOR_THEME_ACCENT_PRIMARY', d=56, lp=None, extra=None):
    """A row that changes a value: `title` at the left, then [minus] value [plus] at the right, drawn as round keys that
    light up while the row has focus. D-pad Left / Right post app event `ev` (Left with PHONE_EV_LEFT, see adjustable());
    Cross posts `ev` like Right. One event for both directions. The value: `text`, or a label bound with `binding`
    (e.g. bind_text(TEXT(4)), set from C), centred in a box vw wide. title=None: just the keys and the value (vw fills
    the row). For a list of choices pass minus='\u2039', plus='\u203a' (< >). Hold: phone_repeat() in C (phone.h).
    extra: more children drawn in the row (e.g. value labels shown by bindings); the row stays one focusable, so a
    column with nav(None) steps onto it (a panel around it would be skipped)."""
    if title is None: vw = w - 2 * (d + 12)
    m = 12 if title is None else 20
    kids = [rect('RECT_%sHi' % name, color=bg, radius=16 if title else h // 2, lp=FILL(), binding=focus_binding())]
    if title: kids.append(label('TXT_%sTitle' % name, title, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(24, 0, 0, 0)),
                                color=color, size=size))
    kids += [_round_key('%sMinus' % name, minus, d, key, accent, LP(d, d, ha='HALIGN_RIGHT', va='VALIGN_CENTER', m=(0, 0, m + d + vw, 0))),
             label('TXT_%s' % name, text, 'WIDGET_SUBHEADER_TEXT', LP(vw, ha='HALIGN_RIGHT', va='VALIGN_CENTER', m=(0, 0, m + d, 0)),
                   color=value_color, size=size, halign='CENTER', binding=binding),
             _round_key('%sPlus' % name, plus, d, key, accent, LP(d, d, ha='HALIGN_RIGHT', va='VALIGN_CENTER', m=(0, 0, m, 0)))]
    kids += extra or []
    return panel('BTN_%s' % name, kids, lp or LP(w, h, ha='HALIGN_CENTER'), [focusable(), selectable(event(ev)), adjustable(ev)])
def slider(name, ev, title, value, maximum, text=' ', binding=None, hint=None, w=640, size=34, color='COLOR_PURE_WHITE',
           value_color='COLOR_THEME_ACCENT_PRIMARY', hint_color='COLOR_TEXT_LIGHT_EMPHASIS_LOW', bg='COLOR_GRAY_XDARK',
           key='COLOR_GRAY_MID', accent='COLOR_THEME_ACCENT_PRIMARY', d=64, lp=None):
    """A slider row: `title` and the value (`text` / `binding`) on top, under them [-] a filling track [+] (the track is
    int `value` of int `maximum`, paths, e.g. INT(0), INT(1)), then `hint` (small, e.g. 'Tap for 1 ms, hold to go
    faster'). Events as stepper(): Left / Right on the row post `ev`; make a held direction speed up in C with
    phone_repeat() (phone.h): fine steps for taps, coarse ones while held."""
    top, keys_y = 18, 18 + size + 22
    h = keys_y + d + (18 + 26 + 16 if hint else 20)
    tw = w - 2 * (24 + d + 20)
    kids = [rect('RECT_%sHi' % name, color=bg, radius=16, lp=FILL(), binding=focus_binding()),
            label('TXT_%sTitle' % name, title, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_LEFT', va='VALIGN_TOP', m=(24, top, 0, 0)), color=color, size=size),
            label('TXT_%s' % name, text, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_RIGHT', va='VALIGN_TOP', m=(0, top, 24, 0)),
                  color=value_color, size=size, binding=binding),
            _round_key('%sMinus' % name, '\u2212', d, key, accent, LP(d, d, ha='HALIGN_LEFT', va='VALIGN_TOP', m=(24, keys_y, 0, 0))),
            meter('METER_%s' % name, tw, 14, binding=bind_meter(value, maximum),
                  lp=LP(tw, 14, ha='HALIGN_LEFT', va='VALIGN_TOP', m=(24 + d + 20, keys_y + (d - 14) // 2, 0, 0))),
            _round_key('%sPlus' % name, '+', d, key, accent, LP(d, d, ha='HALIGN_RIGHT', va='VALIGN_TOP', m=(0, keys_y, 24, 0)))]
    if hint: kids.append(label('TXT_%sHint' % name, hint, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_CENTER', va='VALIGN_TOP', m=(0, keys_y + d + 14, 0, 0)),
                               color=hint_color, size=26))
    return panel('BTN_%s' % name, kids, lp or LP(w, h, ha='HALIGN_CENTER'), [focusable(), selectable(event(ev)), adjustable(ev)])
def _invert_alpha(b):
    """An alpha binding made by bind_alpha (dictionary + default): 100 <-> 0 in every entry and the default."""
    def walk(n):
        if n[0] == 'A' and n[1] in ('value', 'Default') and n[2] == 0x10: n[3] = struct.pack('<q', 100 - struct.unpack('<q', n[3])[0])
        elif n[0] == 'S': [walk(c) for c in n[3]]
    walk(b)
def page_link(n, current=None):
    """Behaviors for an element that opens page n: focusable, focus -> PAGE_<n>, Cross -> the launcher link that loads
    it (page 0 = back to the app's first screen, kept loaded by the app state). current: the page being built
    (a link to it is just focusable: Home is loaded once, a page can't open itself)."""
    from .game import flowop
    if SINGLE: return [focusable(), selectable(goto(n))]   # one screen: the host shows page n (the same on every page)
    if n == current: return [focusable()]
    sel = ITEM('uiScreenSelectableBehavior', V('Name', 'selectable'), V('Flags', 'OP_TRIGGER_FLAGS_ON_SELECT'),
               flowop(HOME_LINK if n == 0 else '%s%d' % (PAGE_LINK, PAGE_MAP.get(n, n))),
               V('HintText', 'IB_SELECT'), V('Message', 'rage__fwuiInputMessageAccept'))
    return [focusable(), ITEM('uiFocusedScriptEventBehavior', V('Name', 'focus'), V('EventChannel', 'CELLPHONE'), V('HashParameter', goto(n))), sel]

# ---- lists: up to 32 rows the app fills from C (phone_list_row ...), on the host's row models (FruitBasket 0.2.9) ----
ROWS_MAX = 32
ROWS = {}          # this build's lists: name -> required (one list per app); App.build adds the host requirement
ROW_FOCUS_NONE = 63   # PhoneList's selector index between moves (host.c RFOCUS_NONE)
def ROW(i, field):
    """Path of row i's field: 'icon' (int: 0 hidden, 1 shown, 1 + k icons[k - 1]), 'value' (int), 'title', 'subtitle'."""
    assert 0 <= i < ROWS_MAX, i
    return 'PhoneRow%d.%s' % (i, {'icon': '_widgetHeaderText', 'value': '_widgetSubheaderText',
                                  'title': '_widgetHeaderRawText', 'subtitle': '_widgetSubheaderRawText'}[field])
def LIST_COUNT(): return 'PhoneList._widgetSubheaderText'   # how many rows show (phone_list_count)
def LIST_FOCUS(): return 'PhoneList._widgetHeaderText'      # phone_list_focus's row (ROW_FOCUS_NONE between moves)
class RowPaths:
    """Row i's paths, for list_view(row=...): r.i, r.icon, r.value, r.title, r.subtitle."""
    def __init__(self, i): self.i = i; self.icon, self.value, self.title, self.subtitle = (ROW(i, f) for f in ('icon', 'value', 'title', 'subtitle'))
def icon_map(path, icons, first=2):
    """BindingSet item: TiledTextureId <- int path through {first + k: icons[k]} (the game's int -> texture name
    dictionary converter)."""
    def ent(k, tex): return S('Item', ['A', 'key', 0x60, struct.pack('<H', len(str(k))) + str(k).encode()], STR(tex))
    return S('Item', S('MemberPath', V('PathType', 'PATH_LOCAL'), V('Path', 'TiledTextureId')),
             S('BindingSetup', V('PathType', 'PATH_ABSOLUTE'), V('Path', path)),
             _typed('Converter', 'rage__fwuiIntHashString64DictionaryConversion', S('Dictionary', *[ent(first + k, t) for k, t in enumerate(icons)])))
def _row_value(kind, path, vmax, color, size, w):
    lp = LP(w, ha='HALIGN_RIGHT', va='VALIGN_CENTER')
    if kind == 'number':     # the int as text (the game's int -> text converter, MaxValue caps it)
        b = bind('RawText', path); kid(b, 'LinkRequests')[3][0][3].append(_typed('Converter', 'rage__fwuiIntValueConversion', AI('MaxValue', vmax)))
        return label('TXT_Value', ' ', 'WIDGET_SUBHEADER_TEXT', lp, color=color, size=size, binding=b, halign='RIGHT')
    if kind == 'time':       # milliseconds as m:ss
        return label('TXT_Value', ' ', 'WIDGET_SUBHEADER_TEXT', lp, color=color, size=size, binding=bind('RawText', path, time=True), halign='RIGHT')
    if kind == 'meter':      # a bar: the value of vmax
        m = meter('METER_Value', w, 12, binding=bind('Value', path), lp=LP(w, 12, ha='HALIGN_RIGHT', va='VALIGN_CENTER'))
        m[3].insert(next(j for j, c in enumerate(m[3]) if c[0] == 'A' and c[1] == 'Value'), AD('Maximum', float(vmax)))
        return m
    raise ValueError('list_view value: None, "number", "time" or "meter", not %r' % (kind,))
def list_view(name, rows=16, icons=(), value=None, value_max=999, chevron=True, subtitle=True, w=800, row_h=None, gap=8,
              empty=None, focus_events=True, required=True, size=36, sub_size=28, title_color='COLOR_PURE_WHITE',
              sub_color='COLOR_TEXT_LIGHT_EMPHASIS_LOW', value_color='COLOR_TEXT_LIGHT_EMPHASIS_MEDIUM', bg='COLOR_GRAY_XXDARK',
              focus_bg='COLOR_GRAY_XDARK', row=None, lp=None):
    """A list the app fills from C: `rows` (1..32) rows in a column the D-pad steps through, inside the page's scroll
    viewer (it follows the selector). Each row: an icon, a title, a second line (subtitle=False: none), a value and a
    chevron. app.c: phone_list_count(0, n) shows rows 0..n-1, phone_list_row(0, i, icon, title, subtitle) sets one
    (icon 0: none, k: icons[k - 1], game textures or app.picture() names), phone_list_value(0, i, v) its value,
    phone_list_focus(0, i) moves the selector. Cross on row i sends PHONE_EV_ROW(i) to app_event, the selector
    landing on it PHONE_EV_ROW_FOCUS(i) (focus_events=False: not). None of the app's 96 events are used.
    value: None, 'number' (up to value_max), 'time' (milliseconds as m:ss) or 'meter' (a bar, value of value_max).
    empty: a text shown while there are no rows. row: your own row content, a function of RowPaths (r.title,
    r.subtitle, r.icon, r.value: paths for bind_text / bind_if / ...) returning the elements drawn in the row (the row
    itself, its focus, events and hiding stay list_view's).
    The rows are the host's (PhoneRow0..31, shared by every app: the app on screen has them), so an app has one list.
    It needs FruitBasket 0.2.9: the build adds that requirement (an older host, or one with lists off, shows the app's
    Needs screen). required=False: no requirement; app.c checks phone_lists_supported() and shows something else."""
    assert 1 <= rows <= ROWS_MAX, 'list_view: 1..%d rows' % ROWS_MAX
    assert not ROWS or name in ROWS, 'one list_view per app (the rows are shared): %s and %s' % (next(iter(ROWS)), name)
    ROWS[name] = required
    row_h = row_h or (112 if subtitle else 88)
    vw = {'number': 120, 'time': 120, 'meter': 140}.get(value, 0)
    out = []
    for i in range(rows):
        r = RowPaths(i)
        kids = [rect('RECT_Bg', color=bg, radius=20, lp=FILL()), rect('RECT_Hi', color=focus_bg, radius=20, lp=FILL(), binding=focus_binding())]
        if row: kids += row(r)
        else:
            x, right = 28, 28
            if icons:
                isz = row_h - 40
                b = merge(S('BindingSet', S('LinkRequests', icon_map(r.icon, icons))), bind_if('Visible', r.icon, 2, op='GREATER_EQUAL'))
                kids.append(image('IMG_Icon', icons[0], LP(isz, isz, ha='HALIGN_LEFT', va='VALIGN_CENTER', m=(x, 0, 0, 0)), binding=b))
                x += isz + 20
            if chevron:
                kids.append(label('TXT_Chevron', '›', 'WIDGET_HEADER_TEXT', LP(ha='HALIGN_RIGHT', va='VALIGN_CENTER', m=(0, 0, right, 0)), color=sub_color, size=size + 8))
                right += 36
            if value:
                kids.append(panel('PAN_Value', [_row_value(value, r.value, value_max, value_color, sub_size + 2, vw)], LP(vw, row_h, ha='HALIGN_RIGHT', va='VALIGN_CENTER', m=(0, 0, right, 0))))
                right += vw + 16
            tlp = LP(ha='HALIGN_STRETCH', va='VALIGN_TOP', m=(x, row_h // 2 - size - 6, right, 0)) if subtitle else LP(ha='HALIGN_STRETCH', va='VALIGN_CENTER', m=(x, 0, right, 0))
            kids.append(label('TXT_Title', ' ', 'WIDGET_SUBHEADER_TEXT', tlp, color=title_color, size=size, binding=bind_text(r.title), ellipsis=True))
            if subtitle:
                kids.append(label('TXT_Sub', ' ', 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_STRETCH', va='VALIGN_TOP', m=(x, row_h // 2 + 2, right, 0)),
                                  color=sub_color, size=sub_size, binding=bind_text(r.subtitle), ellipsis=True))
        beh = [focusable(), selectable('PHONE_ROW_%d' % i)]
        if focus_events: beh.append(ITEM('uiFocusedScriptEventBehavior', V('Name', 'focus'), V('EventChannel', 'CELLPHONE'), V('HashParameter', 'PHONE_ROWF_%d' % i)))
        # hidden until the host says the row shows (icon int > 0): Visible, never alpha (a hidden row must not take the
        # selector), and hidden from the start (no row models yet: nothing shows)
        p = panel('%s_R%d' % (name, i), kids, LP(w, row_h, ha='HALIGN_CENTER'), beh, binding=bind_if('Visible', r.icon, 0, op='GREATER'))
        _set_bool(p, 'Visible', False); out.append(p)
    sf = ITEM('uiSetFocusOnNavigableBehavior', V('Name', 'listFocus'))
    col = stack(name, out, lp or LP(), padding=gap, behaviors=[nav(None), sf], binding=bind('BehaviorSet.Behaviors.listFocus.FocusIndex', LIST_FOCUS()))
    if empty is None: return col
    note = label('%s_Empty' % name, empty, 'WIDGET_SUBHEADER_TEXT', LP(ha='HALIGN_CENTER', m=(0, 24, 0, 24)), color=sub_color, size=sub_size + 4,
                 binding=bind_if('Visible', LIST_COUNT(), 0))
    return stack('%s_Box' % name, [note, col], LP(), padding=0)
