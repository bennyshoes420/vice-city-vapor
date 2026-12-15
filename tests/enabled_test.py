"""enabled= on the SDK's buttons and rows: gray while off, and Cross (and its hint) off unless off_selectable=True."""
from phonekit.ui import INT, button, enabled_if
from phonekit import look


def strings(e, out):
    if isinstance(e, list):
        for x in e: strings(x, out)
    elif isinstance(e, bytes): out.append(e.decode('latin1').rstrip('\0'))
    elif isinstance(e, str): out.append(e)
    return out


def has(e, s): return any(s in x for x in strings(e, []))


ENABLED = 'BehaviorSet.Behaviors.selectable.Enabled'
HINT = 'BehaviorSet.Behaviors.selectable.HintVisible'

b = button('T_GO', 'Go', 300, 100, enabled=INT(0))
assert has(b, ENABLED) and has(b, HINT) and has(b, 'TXT_LabelOff')
assert not has(button('T_GO', 'Go', 300, 100), ENABLED)                     # no enabled=: as before
assert not has(button('T_GO', 'Go', 300, 100, enabled=INT(0), off_selectable=True), ENABLED)

c = look.cell('CELL_A', 'Row', ev='T_GO', enabled=(INT(1), 2, 'GREATER'))
assert has(c, ENABLED) and has(c, 'TXT_CellOff') and has(c, 'LESS_EQUAL')  # the gray copy: the opposite compare
assert not has(look.cell('CELL_A', 'Row', ev='T_GO', enabled=INT(0), off_selectable=True), ENABLED)
assert has(look.cell('CELL_A', 'Row', sub='more', ev='T_GO', enabled=INT(0)), 'TXT_Sub')

assert has(enabled_if((INT(0), 3, 'NOT_EQUAL')), 'NOT_EQUAL')
try: enabled_if((INT(0), 1, 'EQUALS')); raise SystemExit('a bad op passed')
except AssertionError: pass
