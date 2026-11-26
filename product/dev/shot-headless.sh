#!/usr/bin/env bash
# Screenshot the dev build on a private headless sway: no window appears on the desktop in use.
# Usage: shot-headless.sh OUT.png [soffice arguments, e.g. --calc FILE]
# Env:   SHOT_SIZE     output size (default 1920x1080)
#        SHOT_WAIT     seconds to wait for the window before the capture (default 20)
#        LO_PROFILE    profile to copy for the run (default /mnt/games/libreoffice/dev-profile); never written to
#        SAL_FORCE_HC  set to 1 for high contrast; GTK_THEME and the like pass through
# Needs sway, grim.
set -euo pipefail
out="$1"; shift
core="$(cd "$(dirname "$0")/../.." && pwd)"
work=$(mktemp -d)
swaypid=""
cleanup() {
    for p in $(pgrep -x soffice.bin || true); do
        if grep -qa "$work/profile" "/proc/$p/cmdline" 2>/dev/null; then kill "$p" || true; fi
    done
    [ -n "$swaypid" ] && kill "$swaypid" 2>/dev/null || true
    sleep 1
    rm -rf "$work"
}
trap cleanup EXIT

cp -r "${LO_PROFILE:-/mnt/games/libreoffice/dev-profile}" "$work/profile"
rm -f "$work/profile/.lock"
printf 'output HEADLESS-1 resolution %s\ndefault_border none\n' "${SHOT_SIZE:-1920x1080}" > "$work/config"

sockets() { ls "$XDG_RUNTIME_DIR" | grep -E '^wayland-[0-9]+$' || true; }
before=$(sockets)
env -u WAYLAND_DISPLAY -u SWAYSOCK -u DISPLAY WLR_BACKENDS=headless WLR_LIBINPUT_NO_DEVICES=1 WLR_RENDERER=pixman \
    sway -c "$work/config" > "$work/sway.log" 2>&1 &
swaypid=$!
sock=""
for _ in $(seq 40); do
    sock=$(comm -13 <(echo "$before") <(sockets) | head -1)
    [ -n "$sock" ] && break
    sleep 0.25
done
if [ -z "$sock" ]; then
    echo "headless sway did not start" >&2
    exit 1
fi

env -u SWAYSOCK -u DISPLAY WAYLAND_DISPLAY="$sock" GDK_BACKEND=wayland SAL_USE_VCLPLUGIN=gtk3 GSETTINGS_BACKEND=memory \
    "$core/instdir/program/soffice" --norestore --nologo "$@" "-env:UserInstallation=file://$work/profile" \
    >/dev/null 2>&1 &
sleep "${SHOT_WAIT:-20}"
mkdir -p "$(dirname "$out")"
WAYLAND_DISPLAY="$sock" grim "$out"
echo "$out"
