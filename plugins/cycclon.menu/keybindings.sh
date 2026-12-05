#!/bin/bash

# The keybindings list (Super + K) for this menu clone. Omarchy 4.6 shows it as
# a "keybindings" mode of its own menu, which this clone (taken from 4.0) does
# not have, so show it the way 4.5 did: omarchy-menu-keybindings' records in a
# searchable select list, then run the binding picked. This is that script's
# own fallback for a menu without the mode.
set -euo pipefail

records=$(omarchy-menu-keybindings --records)
[[ -n $records ]] || exit 0

selection=$(cut -f1 <<<"$records" |
  omarchy-menu-select "$(omarchy-i18n keybindings.title)" -- --width 800 --height 500) || exit 0
[[ -n $selection ]] || exit 0

record=$(awk -F '\t' -v selection="$selection" '$1 == selection { print; exit }' <<<"$records")
[[ -n $record ]] || exit 0
dispatcher=$(cut -f2 <<<"$record")
arg=$(cut -f3- <<<"$record")

omarchy-menu-keybindings --dispatch "$dispatcher" "$arg"
