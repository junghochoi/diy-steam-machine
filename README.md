# Couch Console

Use a Nintendo Switch Pro Controller as a mouse, switch apps and open a Qt 6 launcher from the couch. Built for Arch Linux with systemd user services. Full window management needs KDE Plasma 6 and KWin.

## Quick install

From this checkout in a graphical session, run **one** command as your regular user.

```bash
./setup-arch.sh          # Desktop controls and app switching
./setup-arch.sh plasma   # Also start Couch Home and the KWin focus watcher
```

The setup script uses sudo for Arch packages, the uinput module and udev rules. Review 70-joymote.rules first. It grants the active local session access to the Pro Controller and permission to generate virtual input. Reconnect the controller after setup. Python 3.13+ and internet access are required. Steam is optional.

For updates, run `git pull --ff-only` then `./install.sh` or `./install.sh plasma`. This rebuilds Couch Home, installs pinned packages into ~/.local/share/joymote-venv and enables and restarts the selected services. Changed files are backed up under ~/.local/share/couch-console-backups before replacement. The virtual environment is updated in place. Edit the repository configs before reinstalling to keep custom mappings.

Desktop mode leaves previously enabled services alone. On Hyprland, skip the KWin watcher. Automatic pausing in games and focusing existing windows depend on KWin. To turn off a previous Plasma setup, run the following command.

```bash
systemctl --user disable --now couch-home.service joymote-focus.service
```

## Where everything lives

The four units in systemd/ install into ~/.config/systemd/user/. Each src/ directory installs under ~/.local/share/ with the same name.

| User service | Implementation | Purpose |
| --- | --- | --- |
| couch-home.service | src/couch-home/main.cpp and Home.qml | Launcher and Steam library |
| controller-switcher.service | src/controller-switcher/switcher.py | Controller Alt+Tab and keyboard shortcut |
| joymote-focus.service | src/joymote-focus/watcher.py and focus.js | KWin focus tracking and pausing Joymote |
| joymote.service | [Joymote](https://github.com/kkoyung/joymote) in joymote-venv/bin/joymote | Desktop input mapping |
| gamepad-osk.service | Optional gamepad-osk-bin package in /usr/lib/systemd/user/ and /usr/bin/gamepad-osk | On-screen keyboard |

The installer adds ~/.local/bin/couch-home and a desktop entry in ~/.local/share/applications/. Files under config/ map to ~/.config/. Adjust couch-home/apps.json for launcher tiles, joymote/config.toml for input and gamepad-osk/config for the keyboard. YouTube and YouTube Music fall back to browser URLs when the Chrome apps are missing.

## Controls

- Move the pointer with the left stick and scroll with the right. ZR clicks and ZL right-clicks.
- Press Minus and Plus together, release, then use the stick or D-pad to switch apps. B accepts and A cancels.
- In Plasma mode, disable “Guide Button Focuses Steam” in Steam controller settings. Press Home to open the launcher. B opens a tile and A closes.
- Capture toggles the optional keyboard.

## Optional on-screen keyboard

Install `gamepad-osk-bin` separately. The installer adds [a systemd drop-in](systemd/gamepad-osk.service.d/60-couch-console.conf) that sets `SDL_VIDEO_ALLOW_SCREENSAVER=1` for the keyboard alone. This lets the screen lock and turn off while the keyboard daemon runs. Other apps can still inhibit idle actions.

The installer leaves keyboard startup up to you. To enable it after installation, run `systemctl --user enable --now gamepad-osk.service`. If the daemon was already running, restart it with `systemctl --user restart gamepad-osk.service` to pick up the setting.

Verify with `systemctl --user show gamepad-osk.service -p Environment`. Look for `SDL_VIDEO_ALLOW_SCREENSAVER=1`.

## Checks and shutdown

```bash
systemctl --user status joymote controller-switcher couch-home joymote-focus
journalctl --user -b -u controller-switcher -u joymote -n 40
~/.local/share/joymote-venv/bin/python -m unittest discover -s src/controller-switcher
QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software ~/.local/bin/couch-home --self-test
```

To stage files without starting services or installing Python dependencies, run `HOME="$(mktemp -d)" ./install.sh files` after installing build dependencies.

To stop the suite and disable startup, stop the watcher first so its cleanup can restore Joymote before shutdown.

```bash
systemctl --user disable --now joymote-focus.service couch-home.service
systemctl --user disable --now controller-switcher.service joymote.service
```

This leaves installed files and device permissions in place.
