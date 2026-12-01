#!/bin/sh
# Legend of Kairi - put the game in your Steam Library as Non-Steam games (s311 deckshortcut).
# Started from the Library, Steam gives the game the Deck's GAME PAD buttons. Started from the Desktop (double-click
# kairi.sh), Steam keeps its desktop layout and B acts as Escape (it opens the game's menu).
#
#   ./steam_shortcut.sh                 add "Legend of Kairi" (and "Legend of Kairi Multiplayer" when kairi-mp.sh is here)
#   ./steam_shortcut.sh --undo          remove only those two entries again (every other Steam shortcut stays as it is)
#   options: --close-steam   close Steam first (steam -shutdown) instead of stopping
#            --user ID       only this Steam account (a number under <Steam>/userdata; default: every account)
#            --steam-dir DIR Steam's folder (default: ~/.local/share/Steam, ~/.steam/steam or the Flatpak one)
#            --install-dir DIR   the Legend of Kairi folder (default: the folder of this file)
#            --autocontinue  TESTS ONLY: the entries start with KAIRI_TEST_AUTOCONTINUE=1 (straight past the title into
#                            the newest save; needs the launcher's test switch). Default off.
#            --dry           say what would change, change nothing
#
# Run it in Desktop Mode (Konsole) while Steam is CLOSED: Steam keeps the list in memory and writes it back when it
# exits, so a change made while it runs would be lost. Then start Steam again: the entries are in your Library.
# Each change backs up shortcuts.vdf first (shortcuts.vdf.pre-kairi-<date>, next to it). Nothing here needs root.
H=$(dirname "$(readlink -f "$0")")
PY=${KAIRI_PY:-python3}
UNDO=0; CLOSE=0; DRY=0; AUTO=0; ONLY=""; SDIR=""; INST=$H
while [ $# -gt 0 ]; do
    case $1 in
        --undo) UNDO=1;;
        --close-steam) CLOSE=1;;
        --dry) DRY=1;;
        --autocontinue) AUTO=1;;
        --user) ONLY=${2:?--user needs an id}; shift;;
        --steam-dir) SDIR=${2:?--steam-dir needs a folder}; shift;;
        --install-dir) INST=${2:?--install-dir needs a folder}; shift;;
        -h|--help) sed -n '2,20p' "$0"; exit 0;;
        *) echo "steam_shortcut.sh: unknown option $1 (see --help)" >&2; exit 2;;
    esac
    shift
done
die() { echo "Legend of Kairi: $*" >&2; exit 1; }

command -v "$PY" >/dev/null 2>&1 || die "python3 is missing (SteamOS has it; on another Linux install python3)."
[ -f "$H/steam_shortcut.py" ] || die "steam_shortcut.py is missing next to this file. Unpack the release again."
INST=$(cd "$INST" 2>/dev/null && pwd -P) || die "No such folder: $INST"
if [ $UNDO -eq 0 ]; then
    [ -f "$INST/kairi.sh" ] || [ -f "$INST/kairi-mp.sh" ] || die "No kairi.sh in $INST. Run this from the Legend of Kairi folder (or pass --install-dir)."
fi

# ---- Steam's folder and its accounts
if [ -z "$SDIR" ]; then
    for d in "$HOME/.local/share/Steam" "$HOME/.steam/steam" "$HOME/.var/app/com.valvesoftware.Steam/.local/share/Steam"; do
        [ -d "$d/userdata" ] && { SDIR=$d; break; }
    done
fi
[ -n "$SDIR" ] && [ -d "$SDIR/userdata" ] || die "Steam's folder was not found. Start Steam once and sign in, or pass --steam-dir."
USERS=""
for u in "$SDIR"/userdata/*; do
    id=${u##*/}
    case $id in ''|*[!0-9]*|0) continue;; esac   # account ids only (userdata/0 = no account)
    [ -n "$ONLY" ] && [ "$id" != "$ONLY" ] && continue
    USERS="$USERS $id"
done
[ -n "$USERS" ] || die "No Steam account under $SDIR/userdata${ONLY:+ with id $ONLY}. Start Steam once and sign in."

# ---- Steam must be closed (it would write its own list back over ours when it exits)
steam_running() { command -v pgrep >/dev/null 2>&1 && { pgrep -x steam >/dev/null 2>&1 || pgrep -x steamwebhelper >/dev/null 2>&1; }; }
game_mode() { command -v pgrep >/dev/null 2>&1 && pgrep -f -- '-gamepadui' >/dev/null 2>&1; }
if [ $DRY -eq 0 ] && steam_running; then
    if [ $CLOSE -eq 0 ] && [ -t 0 ]; then
        printf "Steam is running. Close it now (it comes back when you start it again)? [y/N] "
        read -r a || a=""
        case $a in y|Y|yes|YES) CLOSE=1;; esac
    fi
    [ $CLOSE -eq 1 ] || die "Steam is running. Close Steam first (Steam > Exit in Desktop Mode), or run this with --close-steam."
    game_mode && die "Steam is in Game Mode. Switch to Desktop Mode first (closing Steam here would end the Game Mode session)."
    command -v steam >/dev/null 2>&1 || die "Steam is running and the steam command was not found to close it. Close Steam by hand."
    echo "Closing Steam (steam -shutdown) ..."
    steam -shutdown >/dev/null 2>&1 &
    n=0
    while steam_running; do
        n=$((n + 1))
        [ $n -gt 60 ] && die "Steam did not close within 60 seconds. Close it by hand (Steam > Exit) and run this again."
        sleep 1
    done
    echo "Steam is closed."
fi

LO=""
[ $AUTO -eq 1 ] && LO="KAIRI_TEST_AUTOCONTINUE=1 %command%"
rc_all=0; changed=0
for id in $USERS; do
    C="$SDIR/userdata/$id/config"
    V="$C/shortcuts.vdf"
    echo "== Steam account $id: $V"
    if [ $UNDO -eq 1 ]; then
        [ -f "$V" ] || { echo "no shortcuts.vdf: nothing to remove"; continue; }
        set -- undo "$V"
    else
        mkdir -p "$C" || { rc_all=1; continue; }
        if [ -n "$LO" ]; then set -- add "$V" "$INST" --launch-options "$LO"; else set -- add "$V" "$INST"; fi
    fi
    # dry run first: only a real change gets a backup
    "$PY" -I -B "$H/steam_shortcut.py" "$@" --dry >/dev/null 2>&1; rc=$?
    if [ $rc -eq 3 ]; then "$PY" -I -B "$H/steam_shortcut.py" "$@" --dry | grep -v '^entries '; continue; fi
    if [ $rc -ne 0 ]; then "$PY" -I -B "$H/steam_shortcut.py" "$@" --dry; rc_all=1; continue; fi
    if [ $DRY -eq 1 ]; then "$PY" -I -B "$H/steam_shortcut.py" "$@" --dry; continue; fi
    if [ -f "$V" ]; then
        B="$V.pre-kairi-$(date +%Y%m%d-%H%M%S)"
        [ -e "$B" ] && B="$B-$$"
        cp -p "$V" "$B" || { echo "could not back up $V: not changed"; rc_all=1; continue; }
        echo "backup: $B"
    fi
    "$PY" -I -B "$H/steam_shortcut.py" "$@" || { rc_all=1; continue; }
    changed=1
done
if [ $changed -eq 1 ]; then
    if [ $UNDO -eq 1 ]; then echo "Done. Start Steam again: the Legend of Kairi entries are gone from your Library."
    else echo "Done. Start Steam again: Legend of Kairi is in your Library (Non-Steam). Start it from there (Game Mode, or the Library in Desktop Mode) so the Deck's buttons are the game pad."
    fi
fi
exit $rc_all
