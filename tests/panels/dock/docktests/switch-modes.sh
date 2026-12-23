#!/bin/bash
# SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
# SPDX-License-Identifier: GPL-3.0-or-later
# Run against an installed shell, with its matching DConfig and QML packages.
set -eu

if [[ ${1:-} != --session ]]; then
    exec dbus-run-session -- xvfb-run -a bash "$0" --session
fi

work=$(mktemp -d)
export HOME=$work XDG_RUNTIME_DIR=$work XDG_CONFIG_HOME=$work/config XDG_DATA_HOME=$work/data XDG_CACHE_HOME=$work/cache
export DSG_DCONFIG_BACKEND_TYPE=FileBackend
export QT_QUICK_BACKEND=software QT_QPA_PLATFORM="offscreen:configfile=$work/screens.json"
export QT_LOGGING_RULES='org.deepin.dde.shell.debug=true;org.deepin.dde.shell.dock.debug=true'
cat >"$work/screens.json" <<'JSON'
{"screens":[{"name":"A","x":0,"y":0,"width":1920,"height":1080},
            {"name":"B","x":1920,"y":0,"width":1280,"height":720}]}
JSON

# TaskManager requires a real xcb or Wayland backend.
dde-shell -p org.deepin.ds.dde-apps -p org.deepin.ds.dock \
    -d org.deepin.ds.dock.taskmanager >"$work/shell.log" 2>&1 &
pid=$!
cleanup() {
    kill "$pid" 2>/dev/null || true
    wait "$pid" 2>/dev/null || true
    echo "Shell log at $work/shell.log"
}
trap cleanup EXIT
gdbus wait --session --timeout 15 org.deepin.ds.Dock
properties() {
    gdbus call --session --timeout 5 --dest org.deepin.ds.Dock --object-path /org/deepin/ds/Dock \
        --method "org.freedesktop.DBus.Properties.$1" org.deepin.dde.Dock1 dockDisplayScope "${@:2}"
}

# Wait for the initial view. Each cycle replaces single with A+B twice.
properties Set '<0>'
sleep 2
for round in {1..10}; do
    for mode in 2 1 2 0; do
        properties Set "<$mode>" >/dev/null
        sleep 0.35
        [[ $(properties Get) == "(<$mode>,)" ]]
    done
done
# A retired tray used to emit orientationChanged after 1500 ms.
sleep 2
kill -0 "$pid"
created=$(grep -c 'Loaded Dock panel:' "$work/shell.log")
removed=$(grep -c 'Destroyed applet: "org.deepin.ds.dock"' "$work/shell.log")
echo "Dock panels created $created, retired $removed"
[[ $created -ge 61 && $((created - removed)) == 1 ]]
if grep -E 'TypeError|ReferenceError|Plugin (load|init) failed|Service (load|init|root creation) failed|Unable to assign|singleShot callback error|Binding loop|Loading url failed|Create root failed' "$work/shell.log"; then
    exit 1
fi
