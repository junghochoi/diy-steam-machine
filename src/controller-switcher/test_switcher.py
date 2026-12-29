import unittest
from types import SimpleNamespace
from evdev import ecodes as E
from switcher import Switcher

class Device:
    def __init__(self): self.grabbed = False
    def active_keys(self): return []
    def absinfo(self, code): return SimpleNamespace(min=-100, max=100, value=0)
    def grab(self): self.grabbed = True
    def ungrab(self): self.grabbed = False

class Keyboard:
    def __init__(self): self.events = []; self.held = set()
    def write(self, _, code, value):
        self.events.append((code, value))
        if value: self.held.add(code)
        else: self.held.discard(code)
    def syn(self): pass

class Tests(unittest.TestCase):
    def setUp(self):
        self.now = 0
        self.device, self.keyboard = Device(), Keyboard()
        self.s = Switcher(self.device, self.keyboard, lambda: self.now)
    def event(self, code, value, kind=E.EV_KEY):
        self.s.event(SimpleNamespace(type=kind, code=code, value=value))
        self.s.tick()
    def open(self):
        self.event(E.BTN_SELECT, 1)
        self.event(E.BTN_START, 1)
        self.assertFalse(self.device.grabbed)
        self.event(E.BTN_SELECT, 0)
        self.event(E.BTN_START, 0)
        self.assertTrue(self.device.grabbed)
        self.assertIn(E.KEY_LEFTALT, self.keyboard.held)
    def test_idle_does_not_inject_or_grab(self):
        self.event(E.BTN_SOUTH, 1)
        self.event(E.ABS_X, 100, E.EV_ABS)
        self.assertFalse(self.device.grabbed)
        self.assertEqual(self.keyboard.events, [])
    def test_select_releases_alt_but_waits_for_button_release(self):
        self.open()
        self.event(E.BTN_SOUTH, 1)
        self.assertFalse(self.keyboard.held)
        self.assertTrue(self.device.grabbed)
        self.event(E.BTN_SOUTH, 0)
        self.assertFalse(self.device.grabbed)
    def test_cancel_esc_before_alt_release(self):
        self.open()
        self.event(E.BTN_EAST, 1)
        events = self.keyboard.events
        self.assertLess(events.index((E.KEY_ESC, 1)), events.index((E.KEY_LEFTALT, 0)))
        self.event(E.BTN_EAST, 0)
        self.assertFalse(self.device.grabbed)
    def test_navigation_and_repeat(self):
        self.open()
        self.event(E.ABS_X, -100, E.EV_ABS)
        self.assertIn((E.KEY_LEFTSHIFT, 1), self.keyboard.events)
        self.assertNotIn(E.KEY_LEFTSHIFT, self.keyboard.held)
        count = self.keyboard.events.count((E.KEY_TAB, 1))
        self.now = .5
        self.s.tick()
        self.assertEqual(self.keyboard.events.count((E.KEY_TAB, 1)), count + 1)
        self.event(E.ABS_X, 0, E.EV_ABS)
        self.event(E.BTN_DPAD_RIGHT, 1)
        self.assertEqual(self.keyboard.events.count((E.KEY_TAB, 1)), count + 2)
    def test_cleanup_on_disconnect_or_exit(self):
        self.open()
        self.s.cleanup()
        self.assertFalse(self.keyboard.held)
        self.assertFalse(self.device.grabbed)
    def test_timeout_cancels_and_releases(self):
        self.open()
        self.now = 61
        self.s.tick()
        self.assertFalse(self.keyboard.held)
        self.s.tick()
        self.assertFalse(self.device.grabbed)
    def test_non_neutral_stick_delays_grab(self):
        self.event(E.ABS_X, 100, E.EV_ABS)
        for code, value in [(E.BTN_SELECT, 1), (E.BTN_START, 1), (E.BTN_SELECT, 0), (E.BTN_START, 0)]:
            self.event(code, value)
        self.assertFalse(self.device.grabbed)
        self.event(E.ABS_X, 0, E.EV_ABS)
        self.assertTrue(self.device.grabbed)

if __name__ == '__main__': unittest.main()
