#!/usr/bin/env python3
"""Puffco: control a Puffco Peak Pro from GTA VI's phone (FruitBasket app). Tabs: Puffco, Device, Profiles, Settings.
Every tab fits on one screen: a page only scrolls as far as the selector, and the info rows can't take it.

Values set by app.c (only from app_tick, on the main thread):
  INT(0) battery percent   INT(1) 100 (the meter's max)
  INT(2), INT(4), INT(5), INT(6)  1 while connected. Copies, because a value may have at most 32 bindings on the
         screen and a grayable cell binds its int about 4 times: Puffco tab -> 2, Profiles -> 4, connection -> 5,
         lights -> 6. app.c sets them together.
  TEXT(0) heater "412°F"   TEXT(1) target "485°F"   TEXT(2) device name   TEXT(3) unused (the card's, short)
  TEXT(4) time left in the cycle "0:42 est."   TEXT(5) status   TEXT(6) battery "81% charging"
  TEXT(7) lights "Brightness 78%, stealth on"   TEXT(8) profile "Cloud, 485°F, 0:45"   TEXT(9) state "Heating up"
"""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../sdk/layout'))
from phonekit import App, look
from phonekit.look import pt
from phonekit.ui import *

TABS = {0: 'Puffco', 1: 'Device', 2: 'Profiles', 3: 'Settings'}
TAB_ICONS = [('Puffco', 'home'), ('Device', 'info'), ('Profiles', 'sparkle'), ('Settings', 'sliders')]
ON, ON_PROF, ON_CONN, ON_LIGHTS = (INT(2), 1), (INT(4), 1), (INT(5), 1), (INT(6), 1)
OFF = (INT(2), 0)

app = App(name='Puffco', slug='puffco', glyph='APP_ICON_AI_ASSISTANT_SMALL', version='1.0.1', author='puffco-ps5',
          description="Control a Puffco Peak Pro over the PS5's own Bluetooth",
          about=dict(by='puffco-ps5', links=[], note='Bluetooth: PS5 controller 0, Lorax protocol. Made with FruitBasket SDK'),
          **look.app_args(tabs=len(TABS)))
look.use(app, TABS, TAB_ICONS)


def info(name, title, binding, sep=True):
    return look.cell(name, title, value_binding=binding, focus=False, sep=sep)


def action(name, title, ev, enabled, color=None, sep=True):
    return look.cell(name, title, text_color=color or look.LINK, ev=ev, enabled=enabled, sep=sep)


@app.screen
def home():
    now = look.group('Now', [
        info('ROW_Status', 'Status', bind_text(TEXT(5))),
        info('ROW_State', 'Puffco', bind_text(TEXT(9))),
        info('ROW_Temp', 'Temperature', bind_text(TEXT(0))),
        info('ROW_Left', 'Time left', bind_text(TEXT(4)), sep=False)])
    actions = look.group('Actions', [
        action('ROW_Start', 'Start heat cycle', 'PUFFCO_START', ON),
        action('ROW_Boost', 'Boost', 'PUFFCO_BOOST', ON),
        action('ROW_Stop', 'Stop', 'PUFFCO_STOP', ON, color=look.RED),
        action('ROW_Connect', 'Scan & connect', 'PUFFCO_CONNECT', OFF, sep=False)])
    return stack('STACK_Home', [look.section('SEC_Now', 'Now'), now,
                                look.section('SEC_Act', 'Actions'), actions], LP(), padding=0)


@app.page(1)
def device():
    dev = look.group('Device', [
        info('ROW_Device', 'Name', bind_text(TEXT(2))),
        info('ROW_Battery', 'Battery', bind_text(TEXT(6)), sep=False)])
    bar = panel('PAN_Batt', [meter('METER_Batt', 864 - 2 * pt(15), 16, binding=bind_meter(INT(0), INT(1)))],
                LP(h=pt(20), m=(pt(15), pt(6), pt(15), 0)))
    heat = look.group('Heat', [
        info('ROW_Target', 'Target', bind_text(TEXT(1))),
        info('ROW_Profile', 'Profile', bind_text(TEXT(8)), sep=False)])
    return stack('STACK_Device', [look.section('SEC_Dev', 'Your Puffco'), dev, bar,
                                  look.section('SEC_DHeat', 'Heat'), heat], LP(), padding=0)


@app.page(2)
def profiles():
    now = look.group('Now', [info('ROW_PNow', 'Selected', bind_text(TEXT(8)), sep=False)])
    pick = look.group('Pick', [action('ROW_P%d' % i, 'Profile %d' % (i + 1), 'PUFFCO_PROF%d' % i, ON_PROF, sep=i < 3)
                               for i in range(4)])
    return stack('STACK_Profiles', [look.section('SEC_PNow', 'Heat profile'), now,
                                    look.section('SEC_PPick', 'Switch to'), pick], LP(), padding=0)


@app.page(3)
def settings():
    lights = look.group('Lights', [
        info('ROW_Lights', 'Now', bind_text(TEXT(7))),
        action('ROW_Stealth', 'Stealth mode on / off', 'PUFFCO_STEALTH', ON_LIGHTS),
        action('ROW_BUp', 'Brighter', 'PUFFCO_BRT_UP', ON_LIGHTS),
        action('ROW_BDn', 'Dimmer', 'PUFFCO_BRT_DN', ON_LIGHTS),
        action('ROW_Lantern', 'Lantern on / off', 'PUFFCO_LANTERN', ON_LIGHTS, sep=False)])
    conn = look.group('Connection', [
        action('ROW_Disc', 'Disconnect', 'PUFFCO_DISCONNECT', ON_CONN),
        action('ROW_Forget', 'Forget this Puffco', 'PUFFCO_FORGET', None, color=look.RED),
        action('ROW_Off', 'Power off the Puffco', 'PUFFCO_POWEROFF', ON_CONN, color=look.RED, sep=False)])
    return stack('STACK_Settings', [look.section('SEC_Lights', 'Lights'), lights,
                                    look.section('SEC_Conn', 'Connection'), conn], LP(), padding=0)


if __name__ == '__main__':
    app.main()
