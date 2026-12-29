#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
mode=${1:-desktop}
case "$mode" in
  desktop|plasma|files) ;;
  *) echo "Usage: ./install.sh [desktop|plasma|files]" >&2; exit 2 ;;
esac
if [[ $mode == plasma && ${XDG_CURRENT_DESKTOP:-} != *KDE* ]]; then
  echo "Run plasma mode inside KDE Plasma." >&2; exit 1
fi
share=$HOME/.local/share
venv=$share/joymote-venv
backup=$share/couch-console-backups/$(date +%Y%m%d-%H%M%S)-$$
put() {
  local dest=$HOME/$2
  if [[ -e $dest || -L $dest ]]; then
    if cmp -s "$1" "$dest"; then return; fi
    mkdir -p "$backup/$(dirname "$2")"
    cp -a "$dest" "$backup/$2"
  fi
  install -D -m "$3" "$1" "$dest.tmp.$$"
  mv -Tf "$dest.tmp.$$" "$dest"
}
bash src/couch-home/build.sh
if [[ $mode != files ]]; then
  systemctl --user show-environment >/dev/null
  python -m venv "$venv"
  "$venv/bin/python" -m pip install -r requirements.txt
  "$venv/bin/python" -m unittest discover -s src/controller-switcher
fi
for f in systemd/*.service; do put "$f" ".config/systemd/user/${f##*/}" 644; done
for f in systemd/*.service.d/*.conf; do put "$f" ".config/systemd/user/${f#systemd/}" 644; done
for f in config/*/*; do put "$f" ".$f" 644; done
for f in src/*/*.{py,js,qml,cpp,sh} src/couch-home/couch-home; do
  [[ -f $f ]] || continue
  perm=644
  case "$f" in */couch-home|*.sh) perm=755;; esac
  put "$f" ".local/share/${f#src/}" "$perm"
done
put couch-home .local/bin/couch-home 755
tmp=$(mktemp)
trap 'rm -f "$tmp"' EXIT
python -c 'from pathlib import Path; print(Path("org.local.CouchHome.desktop.in").read_text().replace("@HOME@",str(Path.home())),end="")' > "$tmp"
put "$tmp" .local/share/applications/org.local.CouchHome.desktop 644
if [[ -d $backup ]]; then echo "Previous files saved under $backup"; fi
if [[ $mode == files ]]; then exit 0; fi
units=(joymote.service controller-switcher.service)
if [[ $mode == plasma ]]; then units+=(joymote-focus.service couch-home.service); fi
systemctl --user daemon-reload
systemctl --user enable "${units[@]}"
systemctl --user restart "${units[@]}"
systemctl --user is-active "${units[@]}"
