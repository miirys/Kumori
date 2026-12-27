#!/bin/sh
# Puts the helper that reads the play history on this computer, for the one signed in. It needs
# qml6, Qt WebEngine and Python's GObject bindings. "remove" takes it away with its sign-in.
set -e
cd "$(dirname "$0")/.."
data="${XDG_DATA_HOME:-$HOME/.local/share}"
to="$data/kumori-account-helper"
service="$data/dbus-1/services/app.kumori.Kumori.Account.service"
rm -rf "$to" "$service"
[ "$1" = remove ] && { rm -rf "$data/kumori-account"; exit; }
mkdir -p "$to/assets/fonts" "$to/account" "$data/dbus-1/services"
cp assets/kumori-wordmark.svg "$to/assets/"
cp assets/fonts/Kumori*.ttf "$to/assets/fonts/"
cp account/Account.qml account/look.css account/look.js account/history.js account/pointer.js account/kumori-account "$to/account/"
sed "s|@HERE@|$to|" account/app.kumori.Kumori.Account.service > "$service"
gdbus call --session --dest org.freedesktop.DBus --object-path / --method org.freedesktop.DBus.ReloadConfig > /dev/null
