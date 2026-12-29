#!/usr/bin/python
import os
from pathlib import Path
import re
import signal
import subprocess
import sys

BASE = Path(__file__).resolve().parent
MARKER = Path(os.environ.get('XDG_RUNTIME_DIR', f'/run/user/{os.getuid()}')) / 'joymote-focus-paused'

def ctl(*args):
    return subprocess.run(['systemctl', '--user', *args], capture_output=True, text=True, timeout=10)

def restore():
    if MARKER.exists():
        ctl('reset-failed', 'joymote.service')
        result = ctl('start', 'joymote.service')
        if result.returncode == 0:
            MARKER.unlink(missing_ok=True)
        else:
            print(result.stderr, flush=True)

def is_game(pid, window_class):
    if window_class.lower() in ('steam', 'steamwebhelper'):
        return False
    # Proton assigns the Steam app class to the game selector too.
    # Check its executable before the class shortcut so cursor control remains
    # available in the selector, without exempting MapleStory.exe itself.
    try:
        proc = Path('/proc') / str(int(pid))
        process_name = (proc / 'comm').read_text().strip().lower()
        if process_name in ('steam', 'steamwebhelper', 'ms-launcher.exe'):
            return False
    except (OSError, ValueError):
        pass
    # Electron renames the launcher process to CrBrowserMain. Its first
    # command-line argument still identifies the Windows executable.
    try:
        proc = Path('/proc') / str(int(pid))
        executable = (proc / 'cmdline').read_bytes().split(b'\0', 1)[0]
        executable = executable.decode(errors='replace').strip('"').replace('\\', '/')
        if executable.rsplit('/', 1)[-1].lower() == 'ms-launcher.exe':
            return False
    except (OSError, ValueError):
        pass
    if re.fullmatch(r'steam_app_[1-9][0-9]*', window_class.lower()):
        return True
    try:
        proc = Path('/proc') / str(int(pid))
        env = dict(item.split(b'=', 1) for item in (proc / 'environ').read_bytes().split(b'\0') if b'=' in item)
        return any(env.get(key, b'0').isdigit() and int(env.get(key, b'0')) > 0
                   for key in (b'SteamAppId', b'SteamGameId'))
    except (OSError, ValueError):
        return False

if __name__ == '__main__' and '--restore' in sys.argv:
    restore()
    sys.exit()

if __name__ == '__main__':
    import dbus
    import dbus.service
    from dbus.mainloop.glib import DBusGMainLoop
    from gi.repository import GLib
    DBusGMainLoop(set_as_default=True)
    bus = dbus.SessionBus()
    name = dbus.service.BusName('org.local.JoymoteFocus', bus=bus, do_not_queue=True)
    loop = GLib.MainLoop()
    plugin = 'joymote-focus'

    class FocusWatcher(dbus.service.Object):
        @dbus.service.method('org.local.JoymoteFocus', in_signature='', out_signature='b')
        def ConsoleMode(self):
            return (MARKER.parent / 'couch-home-console').exists()

        @dbus.service.method('org.local.JoymoteFocus', in_signature='ss', out_signature='')
        def Focus(self, pid, window_class):
            if is_game(pid, window_class):
                if ctl('is-active', '--quiet', 'joymote.service').returncode == 0:
                    MARKER.touch()
                    result = ctl('stop', 'joymote.service')
                    if result.returncode:
                        print(result.stderr, flush=True)
                    else:
                        print(f'Paused Joymote: {window_class} (PID {pid})', flush=True)
            elif MARKER.exists():
                restore()
                print('Restored Joymote after leaving game', flush=True)

    watcher = FocusWatcher(bus, '/Focus')
    # Reload on startup so the current focus is always reported after a restart.
    first = True
    def ensure_script():
        global first
        try:
            scripting = dbus.Interface(bus.get_object('org.kde.KWin', '/Scripting'), 'org.kde.kwin.Scripting')
            if first and scripting.isScriptLoaded(plugin):
                scripting.unloadScript(plugin)
            first = False
            if not scripting.isScriptLoaded(plugin):
                # KWin overloads this method; dbus-python's introspection map
                # may select the one-argument version. Specify both strings.
                script_id = int(scripting.loadScript(str(BASE / 'focus.js'), plugin, signature='ss'))
                if script_id < 0:
                    raise RuntimeError('KWin rejected focus.js')
                script = dbus.Interface(bus.get_object('org.kde.KWin', f'/Scripting/Script{script_id}'), 'org.kde.kwin.Script')
                script.run()
                def check_loaded():
                    try:
                        if scripting.isScriptLoaded(plugin):
                            print('KWin focus watcher loaded', flush=True)
                        else:
                            print('KWin script exited during startup; inspect plasma-kwin_wayland.service logs', flush=True)
                    except dbus.DBusException as error:
                        print(f'Could not verify KWin script: {error}', flush=True)
                    return GLib.SOURCE_REMOVE
                GLib.timeout_add(500, check_loaded)
        except Exception as error:
            restore()
            print(f'Waiting for KWin: {error}', flush=True)
        return True

    def shutdown(*_):
        loop.quit()
    signal.signal(signal.SIGTERM, shutdown)
    signal.signal(signal.SIGINT, shutdown)
    def initial_load():
        ensure_script()
        return GLib.SOURCE_REMOVE

    GLib.idle_add(initial_load)
    GLib.timeout_add_seconds(5, ensure_script)
    try:
        loop.run()
    finally:
        restore()
        try:
            dbus.Interface(bus.get_object('org.kde.KWin', '/Scripting'), 'org.kde.kwin.Scripting').unloadScript(plugin)
        except dbus.DBusException:
            pass
