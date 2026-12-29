#!/usr/bin/env python3
"""Pro Controller app switching. Observe normally; grab only during switching."""
import logging
import select
import signal
import subprocess
import time
from evdev import InputDevice, UInput, ecodes as E, list_devices

log = logging.getLogger('controller-switcher')
CHORD = {E.BTN_SELECT, E.BTN_START}
DPAD = {E.BTN_DPAD_LEFT: -1, E.BTN_DPAD_UP: -1,
        E.BTN_DPAD_RIGHT: 1, E.BTN_DPAD_DOWN: 1}
KEYS = [E.KEY_LEFTALT, E.KEY_LEFTSHIFT, E.KEY_TAB, E.KEY_ESC]

class Switcher:
    def __init__(self, device, keyboard, clock=time.monotonic):
        self.device, self.keyboard, self.clock = device, keyboard, clock
        self.buttons = set(device.active_keys())
        self.axes = {}
        self.ranges = {}
        for code in (E.ABS_X, E.ABS_Y, E.ABS_RX, E.ABS_RY, E.ABS_HAT0X, E.ABS_HAT0Y):
            info = device.absinfo(code)
            if info is not None:
                self.axes[code] = info.value
                self.ranges[code] = (info.min, info.max)
        self.mode = 'idle'
        self.pending_until = 0
        self.deadline = 0
        self.direction = 0
        self.repeat_at = 0
        self.grabbed = False
        self.capture_pressed = False

    def key(self, code, value):
        self.keyboard.write(E.EV_KEY, code, value)
        self.keyboard.syn()

    def tap(self, code):
        self.key(code, 1)
        self.key(code, 0)

    def axis(self, code):
        if code not in self.ranges:
            return 0
        low, high = self.ranges[code]
        if high == low:
            return 0
        return (2 * self.axes[code] - high - low) / (high - low)

    def neutral(self):
        return not self.buttons and all(abs(self.axis(code)) < .3 for code in self.axes)

    def step(self, direction):
        if direction < 0:
            self.key(E.KEY_LEFTSHIFT, 1)
        self.tap(E.KEY_TAB)
        if direction < 0:
            self.key(E.KEY_LEFTSHIFT, 0)

    def open(self):
        # Wait until combo releases and sticks center, so other readers have
        # received releases before their event stream is temporarily grabbed.
        self.device.grab()
        self.grabbed = True
        self.mode = 'active'
        self.deadline = self.clock() + 60
        self.direction = 0
        self.key(E.KEY_LEFTALT, 1)
        self.step(1)
        log.info('Switcher opened: B selects, A cancels')

    def finish(self, cancel=False):
        if cancel:
            self.tap(E.KEY_ESC)
        self.key(E.KEY_LEFTSHIFT, 0)
        self.key(E.KEY_LEFTALT, 0)
        self.mode = 'draining'
        self.deadline = self.clock() + 3
        log.info('Switcher %s', 'cancelled' if cancel else 'selected')

    def cleanup(self):
        try:
            if self.mode == 'active':
                self.tap(E.KEY_ESC)
            for key in KEYS:
                self.key(key, 0)
        finally:
            if self.grabbed:
                try:
                    self.device.ungrab()
                except OSError:
                    pass
            self.grabbed = False
            self.mode = 'idle'

    def event(self, event):
        if event.type == E.EV_SYN and event.code == E.SYN_DROPPED:
            # Recover safely from an input overflow instead of leaving Alt held.
            self.cleanup()
            self.capture_pressed = False
            self.buttons = set(self.device.active_keys())
            for code in self.axes:
                self.axes[code] = self.device.absinfo(code).value
            return
        if event.type == E.EV_KEY:
            # Capture opens the OSK even when Joymote is paused in a game.
            # Act on release so the OSK grab cannot swallow this release.
            if event.code == E.BTN_Z:
                if event.value == 1:
                    self.capture_pressed = self.mode == 'idle'
                elif event.value == 0:
                    requested = self.capture_pressed
                    self.capture_pressed = False
                    if requested and self.mode == 'idle':
                        try:
                            subprocess.run(['/usr/bin/gamepad-osk', '--toggle'],
                                           timeout=2, check=True)
                        except (OSError, subprocess.SubprocessError) as error:
                            log.warning('Could not open keyboard: %s', error)
                return
            if event.value == 1:
                self.buttons.add(event.code)
            elif event.value == 0:
                self.buttons.discard(event.code)
            if self.mode == 'idle' and CHORD <= self.buttons:
                self.mode = 'pending'
                self.pending_until = self.clock() + 3
            elif self.mode == 'active' and event.value == 1:
                if event.code == E.BTN_SOUTH:
                    self.finish()
                elif event.code == E.BTN_EAST or CHORD <= self.buttons:
                    self.finish(cancel=True)
        elif event.type == E.EV_ABS and event.code in self.axes:
            self.axes[event.code] = event.value

    def tick(self):
        now = self.clock()
        if self.mode == 'pending':
            if now > self.pending_until:
                self.mode = 'idle'
            elif self.neutral():
                self.open()
        elif self.mode == 'draining':
            if self.neutral() or now > self.deadline:
                self.cleanup()
        elif self.mode == 'active':
            if now > self.deadline:
                self.finish(cancel=True)
                return
            values = [self.axis(c) for c in (E.ABS_X, E.ABS_Y, E.ABS_HAT0X, E.ABS_HAT0Y)]
            axis = max(values, key=abs)
            direction = (1 if axis > .55 else -1 if axis < -.55 else 0)
            for code, value in DPAD.items():
                if code in self.buttons:
                    direction = value
                    break
            if direction != self.direction:
                self.direction = direction
                if direction:
                    self.step(direction)
                    self.repeat_at = now + .45
            elif direction and now >= self.repeat_at:
                self.step(direction)
                self.repeat_at = now + .22


def find_controller():
    for path in list_devices():
        device = InputDevice(path)
        keys = set(device.capabilities().get(E.EV_KEY, []))
        if (device.info.vendor == 0x057e and device.info.product == 0x2009
                and CHORD | {E.BTN_SOUTH, E.BTN_EAST} <= keys):
            return device
        device.close()
    return None


def main():
    logging.basicConfig(level=logging.INFO, format='%(message)s')
    running = True
    def stop(*_):
        nonlocal running
        running = False
    signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGINT, stop)
    with UInput({E.EV_KEY: KEYS}, name='Controller App Switcher') as keyboard:
        log.info('Ready; waiting for Pro Controller')
        while running:
            device = find_controller()
            if device is None:
                time.sleep(1)
                continue
            switcher = None
            try:
                switcher = Switcher(device, keyboard)
                log.info('Listening on %s (%s)', device.path, device.name)
                while running:
                    ready, _, _ = select.select([device], [], [], .02)
                    if ready:
                        for event in device.read():
                            switcher.event(event)
                    switcher.tick()
            except OSError as error:
                log.warning('Controller unavailable: %s', error)
                time.sleep(1)
            finally:
                if switcher is not None:
                    switcher.cleanup()
                device.close()

if __name__ == '__main__':
    main()
