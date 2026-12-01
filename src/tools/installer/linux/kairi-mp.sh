#!/bin/sh
# Legend of Kairi (KH2 Sora in Breath of the Wild) - Linux / Steam Deck launcher, MULTIPLAYER (s292 mp1b).
# The twin of kairi.sh (single player) and of the Windows release's "Play Legend of Kairi Multiplayer.bat"
# (tools/installer/gameside.py launcher_text, multi). Copied by install.sh into the install folder; running install.sh (or
# update.sh) again replaces this file but KEEPS multiplayer.txt (your friend's address + the room key).
#
#   ./kairi-mp.sh            play with your friend (asks for the address + room key the first time, when it can)
#   ./kairi-mp.sh --setup    change your friend's address or the room key (in a terminal: Desktop Mode > Konsole)
#
# Steam: Desktop Mode > Steam > Games > Add a Non-Steam Game to My Library > Browse > this file (no Proton / compatibility tool).
# Everybody needs Tailscale (one tailnet, or the PC shared with you), the very same Legend of Kairi release, the same room key.
# The Steam Deck build plays with ONE friend (2 players).
#
# multiplayer.txt (next to this file, chmod 600 — only you can read it):
#   PEERS=tyler-pc:7790             your friend's Tailscale name or IP (:7790 is added when there is no port)
#   ROOMKEY=the same secret words   12 to 64 letters, numbers, spaces, . - _ (the same for everybody)
#   PLAYERNAME=Sora                 optional name shown over Sora (1 to 15 chars; default Sora)
#   NETPORT=7790                    optional local UDP port (1024 to 65535; omitted when default 7790)
R=$(dirname "$(readlink -f "$0")")
LOGS="$R/logs"
CFG="$R/multiplayer.txt"
mkdir -p "$LOGS"
say() {  # an error the player must see: a box when there is a screen (Game Mode has none of the terminal), and the log
    echo "[kairi] $*" >> "$LOGS/last.log"
    echo "Legend of Kairi: $*" >&2
    command -v zenity >/dev/null 2>&1 && zenity --error --title="Legend of Kairi" --width=420 --text="$*" >/dev/null 2>&1
    exit 1
}

# ---- the settings: read (never sourced: it is plain text), checked the way the Windows installer's box checks them
cfg_get() { [ -f "$CFG" ] && tr -d '\r' < "$CFG" | sed -n "s/^[[:blank:]]*$1[[:blank:]]*=[[:blank:]]*//p" | head -n 1 | sed 's/[[:blank:]]*$//'; }
# one IPv4 address OR Tailscale MagicDNS name with an optional :port -> "<host_or_ip>:<port>" on stdout, or nothing
# (matches runtime/sora_net_sock.h nsock_parse_addr + gameside.py parse_friends)
peer_ok() {
    awk -v s="$1" 'BEGIN {
        gsub(/^[ \t]+|[ \t]+$/, "", s)
        if (s == "" || index(s, "[") == 1) exit 1
        n = split(s, hp, ":")
        if (n > 2) exit 1
        host = hp[1]
        if (n == 2) {
            if (hp[2] !~ /^[0-9]+$/ || length(hp[2]) > 5) exit 1
            p = hp[2] + 0
            if (p < 1 || p > 65535) exit 1
        } else p = 7790
        if (host ~ /^[0-9][0-9]?[0-9]?\.[0-9][0-9]?[0-9]?\.[0-9][0-9]?[0-9]?\.[0-9][0-9]?[0-9]?$/) {
            split(host, o, ".")
            for (i = 1; i <= 4; i++) if (o[i] + 0 > 255) exit 1
            if (o[1] + 0 == 0 || o[1] + 0 == 127 || o[1] + 0 >= 224) exit 1
            printf "%d.%d.%d.%d:%d\n", o[1], o[2], o[3], o[4], p
            exit 0
        }
        if (length(host) < 1 || length(host) > 253) exit 1
        if (host !~ /^[A-Za-z0-9.-]+$/) exit 1
        if (substr(host, 1, 1) == "." || substr(host, 1, 1) == "-") exit 1
        if (substr(host, length(host), 1) == "-") exit 1
        if (index(host, "..") > 0) exit 1
        if (host ~ /^[0-9.]+$/) exit 1
        printf "%s:%d\n", host, p
    }'
}
name_ok() {  # optional 1..15 of A-Z a-z 0-9 space . _ -
    # (s307 q5) own variable name: sh has no locals, and setup_box keeps the friend's address in n (n=${#1} wrote PEERS=<key length>)
    _kmp_len=${#1}
    [ "$_kmp_len" -ge 1 ] && [ "$_kmp_len" -le 15 ] && [ -z "$(printf '%s' "$1" | tr -d 'A-Za-z0-9 ._-')" ]
}
port_ok() {  # empty -> 7790; else 1024..65535
    awk -v s="$1" 'BEGIN {
        gsub(/^[ \t]+|[ \t]+$/, "", s)
        if (s == "") { print 7790; exit 0 }
        if (s !~ /^[0-9]+$/ || length(s) > 5) exit 1
        v = s + 0
        if (v < 1024 || v > 65535) exit 1
        print v
    }'
}
key_ok() {   # 12..64 of A-Z a-z 0-9 space . _ -   (s293 mpsec5 "Require 12+ typed": the game refuses a shorter key too)
    _kmp_len=${#1}
    [ "$_kmp_len" -ge 12 ] && [ "$_kmp_len" -le 64 ] && [ -z "$(printf '%s' "$1" | tr -d 'A-Za-z0-9 ._-')" ]
}
key_warn() {   # (s292 keywarn; since s293 a key under 12 is refused, so a key key_ok takes gets no warning)
    [ "${#1}" -lt 12 ] && echo "Too short: a room key needs 12 or more characters. Use m (make one)."
}
make_key() {
    k=$(LC_ALL=C tr -dc 'abcdefghjkmnpqrstuvwxyz23456789' < /dev/urandom | head -c 12)
    echo "kairi-$(echo "$k" | cut -c1-4)-$(echo "$k" | cut -c5-8)-$(echo "$k" | cut -c9-12)"
}
cfg_write() {   # $1 = peer, $2 = key, $3 = player name, $4 = port; only you can read the file (chmod 600)
    # (s292 review L6) umask only in a subshell around the write: the game started later keeps the normal file modes
    ( umask 077
      { echo "# Legend of Kairi multiplayer (kairi-mp.sh). Change with: ./kairi-mp.sh --setup"
        echo "PEERS=$1"
        echo "ROOMKEY=$2"
        [ -n "${3:-}" ] && echo "PLAYERNAME=$3"
        [ -n "${4:-}" ] && [ "${4:-7790}" != "7790" ] && echo "NETPORT=$4"
        true; } > "$CFG.new" ) && mv -f "$CFG.new" "$CFG" && chmod 600 "$CFG"
}
ts_bin() {      # (s307 q5) the tailscale program: PATH, else deck-tailscale's /opt/tailscale (its PATH line in /etc/profile.d
                # reaches only sessions started after the install: Konsole in the same Desktop session did not find it)
    command -v tailscale 2>/dev/null && return 0
    [ -x "${TS_OPT:-/opt/tailscale}/tailscale" ] && echo "${TS_OPT:-/opt/tailscale}/tailscale"
}
my_addr() {     # this Deck's own Tailscale IPv4 address (read-only: never installs or starts Tailscale)
    _kmp_ts=$(ts_bin) && [ -n "$_kmp_ts" ] && "$_kmp_ts" ip -4 2>/dev/null | head -n 1
}
my_ts_name() {  # this Deck's own Tailscale MagicDNS name (read-only best effort)
    _kmp_ts=$(ts_bin) && [ -n "$_kmp_ts" ] && command -v python3 >/dev/null 2>&1 || return 0
    "$_kmp_ts" status --json 2>/dev/null | python3 -I -B -c '
import json, sys
try:
    s = (json.load(sys.stdin) or {}).get("Self") or {}
    print((s.get("DNSName") or s.get("HostName") or "").strip().rstrip("."))
except Exception:
    pass
' 2>/dev/null | head -n 1
}
my_host() {     # this Deck's own hostname (read-only; falls back to /etc/hostname and /proc/sys/kernel/hostname on SteamOS/Arch)
    h=""
    command -v hostname >/dev/null 2>&1 && h=$(hostname 2>/dev/null | head -n 1)
    [ -z "$h" ] && [ -r "${ETC_HOSTNAME:-/etc/hostname}" ] && h=$(head -n 1 "${ETC_HOSTNAME:-/etc/hostname}" 2>/dev/null)
    [ -z "$h" ] && [ -r "${PROC_HOSTNAME:-/proc/sys/kernel/hostname}" ] && h=$(head -n 1 "${PROC_HOSTNAME:-/proc/sys/kernel/hostname}" 2>/dev/null)
    printf '%s' "$h" | tr -d '\r' | sed 's/^[[:blank:]]*//; s/[[:blank:]]*$//; s/\.$//'
}
is_self_peer() {  # $1 = host (without :port), $2 = my_ip, $3 = my_ts_name, $4 = my_host (optional; defaults to my_host)
    h=$(printf '%s' "$1" | tr '[:upper:]' '[:lower:]' | sed 's/\.$//')
    [ "$h" = "localhost" ] || [ "$h" = "localhost.localdomain" ] && return 0
    [ -n "$2" ] && [ "$h" = "$(printf '%s' "$2" | tr '[:upper:]' '[:lower:]')" ] && return 0
    if [ -n "$3" ]; then
        tn=$(printf '%s' "$3" | tr '[:upper:]' '[:lower:]' | sed 's/\.$//')
        ts=${tn%%.*}
        [ "$h" = "$tn" ] || [ "$h" = "$ts" ] && return 0
    fi
    mh=${4-$(my_host)}
    if [ -n "$mh" ]; then
        hn=$(printf '%s' "$mh" | tr '[:upper:]' '[:lower:]' | sed 's/\.$//')
        hs=${hn%%.*}
        [ "$h" = "$hn" ] || [ "$h" = "$hs" ] && return 0
    fi
    return 1
}

fmt_mine() {  # $1 = ts_name, $2 = ip, $3 = port -> paste-ready "name[:port] (ip[:port])" (7790 omits :port)
    s=""; [ -n "$3" ] && [ "$3" != "7790" ] && s=":$3"
    if [ -n "$1" ] && [ -n "$2" ]; then printf '%s%s (%s%s)' "$1" "$s" "$2" "$s"
    elif [ -n "$1" ]; then printf '%s%s' "$1" "$s"
    elif [ -n "$2" ]; then printf '%s%s' "$2" "$s"
    fi
}

setup_tty() {   # the text prompt (a terminal: Konsole in Desktop Mode, or ssh)
    P=$(cfg_get PEERS); K=$(cfg_get ROOMKEY); N=$(cfg_get PLAYERNAME); PT=$(port_ok "$(cfg_get NETPORT)" 2>/dev/null || echo 7790)
    [ -z "$N" ] && N="Sora"
    echo "Legend of Kairi multiplayer set up (the Steam Deck plays with ONE friend)."
    me=$(my_addr); mename=$(my_ts_name)
    mine_s=$(fmt_mine "$mename" "$me" "$PT")
    if [ -n "$mine_s" ]; then
        echo "Send your friend YOUR address: $mine_s  port $PT"
    else
        echo "(Tailscale was not found on this Deck. Install Tailscale and sign in so your friend can reach you.)"
    fi
    while :; do
        printf "Your name (shown over Sora, 1-15 chars) [Enter = %s]: " "$N"
        read -r nm || exit 1
        nm=$(printf '%s' "$nm" | sed 's/^[[:blank:]]*//; s/[[:blank:]]*$//')
        [ -z "$nm" ] && nm=$N
        name_ok "$nm" && { N=$nm; break; }
        echo "Your name can be 1 to 15 letters, numbers, spaces, dots, dashes or _."
    done
    while :; do
        printf "Your friend's Tailscale name or address (like tyler-pc or 100.101.102.103)%s: " "${P:+ [Enter = $P]}"
        read -r a || exit 1
        [ -z "$a" ] && a=$P
        n=$(peer_ok "$a") && {
            if is_self_peer "${n%:*}" "$me" "$mename"; then
                echo "${n%:*} is this Deck's own address. Put your FRIEND's address here, and send them yours."
                continue
            fi
            P=$n; break
        }
        echo "\"$a\" is not a Tailscale name (like tyler-pc) or IPv4 address (like 100.101.102.103[:7790])."
    done
    while :; do
        printf "Room key (the same for both of you; 12 to 64 letters, numbers, spaces, . - _)%s, or m = make one: " "${K:+ [Enter = keep it]}"
        read -r k || exit 1
        [ -z "$k" ] && k=$K
        [ "$k" = "m" ] && { k=$(make_key); echo "Your new room key: $k   (send it privately, separately from your address)"; }
        k=$(printf '%s' "$k" | sed 's/^[[:blank:]]*//; s/[[:blank:]]*$//')
        key_ok "$k" && { K=$k; break; }
        [ -n "$k" ] && [ "${#k}" -lt 12 ] && { key_warn "$k"; continue; }
        echo "The room key needs 12 to 64 letters, numbers, spaces, dots, dashes or _. Use m (make one)."
    done
    while :; do
        printf "Local UDP port (1024-65535) [Enter = %s]: " "$PT"
        read -r pt || exit 1
        [ -z "$pt" ] && pt=$PT
        pn=$(port_ok "$pt") && { PT=$pn; break; }
        echo "Port must be between 1024 and 65535 (default 7790)."
    done
    cfg_write "$P" "$K" "$N" "$PT" || { echo "Could not write $CFG."; exit 1; }
    mine_after=$(fmt_mine "$mename" "$me" "$PT")
    [ -n "$mine_after" ] && [ "$mine_after" != "$mine_s" ] && echo "Send your friend YOUR address: $mine_after  port $PT"
    echo "Saved in $CFG (chmod 600). Start ./kairi-mp.sh (or its Steam shortcut) to play."
}
setup_box() {   # GUESS (not tried on a Deck): zenity entry boxes when there is a screen but no terminal (Desktop Mode, Steam)
    command -v zenity >/dev/null 2>&1 || return 1
    me=$(my_addr); mename=$(my_ts_name)
    p0=$(port_ok "$(cfg_get NETPORT)" 2>/dev/null || echo 7790)
    n0=$(cfg_get PLAYERNAME); [ -z "$n0" ] && n0="Sora"
    nm=$(zenity --entry --title="Legend of Kairi multiplayer" --width=460 \
        --text="Your name (shown over Sora, 1 to 15 letters/numbers):" \
        --entry-text="$n0" 2>/dev/null) || return 1
    nm=$(printf '%s' "$nm" | sed 's/^[[:blank:]]*//; s/[[:blank:]]*$//')
    [ -z "$nm" ] && nm="Sora"
    name_ok "$nm" || say "Your name can be 1 to 15 letters, numbers, spaces, dots, dashes or _. Start Legend of Kairi Multiplayer again."
    mine_s=$(fmt_mine "$mename" "$me" "$p0")
    mine_note=""
    [ -n "$mine_s" ] && mine_note=$(printf '\nYours (send to your friend): %s' "$mine_s")
    a=$(zenity --entry --title="Legend of Kairi multiplayer" --width=460 \
        --text="Your friend's Tailscale name (like tyler-pc) or address (like 100.101.102.103). The Steam Deck plays with ONE friend.$mine_note" \
        --entry-text="$(cfg_get PEERS)" 2>/dev/null) || return 1
    n=$(peer_ok "$a") || say "\"$a\" is not a Tailscale name (like tyler-pc) or IPv4 address (like 100.101.102.103[:7790]). Start Legend of Kairi Multiplayer again."
    is_self_peer "${n%:*}" "$me" "$mename" && say "${n%:*} is this Deck's own address. Put your FRIEND's address here, and send them yours."
    k0=$(cfg_get ROOMKEY); [ -z "$k0" ] && k0=$(make_key)
    k=$(zenity --entry --title="Legend of Kairi multiplayer" --width=460 \
        --text="Room key: the same secret words for you and your friend (12 to 64 letters, numbers, spaces, . - _). Send it privately, separately from your address." \
        --entry-text="$k0" 2>/dev/null) || return 1
    k=$(printf '%s' "$k" | sed 's/^[[:blank:]]*//; s/[[:blank:]]*$//')
    key_ok "$k" || say "The room key needs 12 to 64 letters, numbers, spaces, dots, dashes or _. Start Legend of Kairi Multiplayer again."
    pt=$(zenity --entry --title="Legend of Kairi multiplayer" --width=460 \
        --text="Local UDP port (1024 to 65535; leave 7790 unless another program uses it):" \
        --entry-text="$p0" 2>/dev/null) || return 1
    pn=$(port_ok "$pt") || say "Port must be between 1024 and 65535 (default 7790). Start Legend of Kairi Multiplayer again."
    cfg_write "$n" "$k" "$nm" "$pn"
}

if [ "$1" = "--setup" ]; then
    if [ -t 0 ]; then setup_tty; exit 0; fi
    setup_box && exit 0
    say "Run $R/kairi-mp.sh --setup in a terminal (Desktop Mode > Konsole) to put in your friend's address and the room key."
fi

PEERS=$(peer_ok "$(cfg_get PEERS)")
ROOMKEY=$(cfg_get ROOMKEY)
if [ -z "$PEERS" ] || ! key_ok "$ROOMKEY"; then
    if [ -t 0 ]; then setup_tty
    elif ! setup_box; then
        say "Multiplayer still needs your friend's address and a room key. In Desktop Mode open Konsole and run: $R/kairi-mp.sh --setup"
    fi
    PEERS=$(peer_ok "$(cfg_get PEERS)"); ROOMKEY=$(cfg_get ROOMKEY)
    [ -n "$PEERS" ] && key_ok "$ROOMKEY" || say "Multiplayer still needs your friend's address and a room key: $R/kairi-mp.sh --setup"
fi

[ -f "$LOGS/last.log" ] && mv -f "$LOGS/last.log" "$LOGS/prev.log"
echo "[kairi] $(date) start (multiplayer), install folder $R" > "$LOGS/last.log"

EXE="$R/bin/savagewind"
SW="$R/sw"
[ -x "$EXE" ] || say "The game program is missing ($EXE). Run install.sh again."
[ -d "$SW/extracted" ] || say "The Savage Wind game files are missing ($SW/extracted). Run install.sh again."
# one game at a time (this install's program)
if pgrep -f "^$EXE" >/dev/null 2>&1; then say "Legend of Kairi is already running. Close that game first, then start this again."; fi
# the game code Savage Wind set up must be the one this release's program was made for (data/GAME_ID, written by install.sh)
if [ -f "$R/data/GAME_ID" ]; then
    want=$(cat "$R/data/GAME_ID"); have=$(cat "$SW/extracted/swgame.so.id" 2>/dev/null)
    [ "$want" = "$have" ] || say "Savage Wind's game code is not the one this Legend of Kairi was made for. Run install.sh again: it fixes it."
fi
# the body files, and data/BUILD_ID (written by install.sh once every data file checked out) = manifest.json's build id
for k in sora_model.bin sora_pose.bin sora_motion.bin forms/roxas_model.bin ragmap/sora.bin hud/camp_seq.bin; do
    [ -f "$R/data/$k" ] || say "Legend of Kairi's files are incomplete ($k is missing). Run install.sh again."
done
want=$(sed -n 's/.*"build_id": *"\([0-9a-f]*\)".*/\1/p' "$R/manifest.json" 2>/dev/null | head -n 1)
if [ -n "$want" ]; then
    [ "$(cat "$R/data/BUILD_ID" 2>/dev/null)" = "$want" ] || say "Legend of Kairi's files are from another version. Run install.sh again."
fi

export SORA_ROOT="$R"
export SAVAGEWIND_DATA_ROOT="$SW"
export SAVAGEWIND_SORA=1
export SAVAGEWIND_SORA_DIR="$R/bin"
export SAVAGEWIND_SORA_RELOAD=0
export SAVAGEWIND_SORA_LIVE=
# multiplayer: UDP port 7790; shared enemy HP, enemies act the same, enemy attacks synced. The room's other co-op parts
# (loot, map objects, menus that do not pause, the room clock) are on by the mod's own defaults in a room with a key;
# shared world flags stay off. SORA_SOLO = 0 here, never unset (s292 review H1): savagewind fills an UNSET variable from
# bin/kairi_env.txt when one is there (runtime/kairi_env.h), and a SOLO=1 in it would keep co-op off. 0 = not solo (sora_net.h)
export SAVAGEWIND_SORA_SOLO=0
export SAVAGEWIND_SORA_NET=1
PLAYERNAME=$(cfg_get PLAYERNAME)
name_ok "$PLAYERNAME" || PLAYERNAME="Sora"
export SAVAGEWIND_SORA_NET_NAME="$PLAYERNAME"
NETPORT=$(port_ok "$(cfg_get NETPORT)" 2>/dev/null || echo 7790)
[ "$NETPORT" != "7790" ] && export SAVAGEWIND_SORA_NET_PORT="$NETPORT"
export SAVAGEWIND_SORA_NET_PEERS="$PEERS"
export SAVAGEWIND_SORA_NET_KEY="$ROOMKEY"
REL=$(cat "$R/VERSION" 2>/dev/null | head -n 1 | tr -cd '0-9A-Za-z._+-')
[ -n "$REL" ] && export SAVAGEWIND_SORA_NET_RELEASE="$REL"
export SAVAGEWIND_LINK_EDMG=1
export SAVAGEWIND_LINK_ESYNC=1
export SAVAGEWIND_LINK_ESYNC_ATK=3
# Savage Wind's own update check off (it would offer the stock program over the mod's), vertex-copy feature off (as Windows)
export SAVAGEWIND_NO_UPDATE_CHECK=1
export SAVAGEWIND_VK_VDYN=0
# title logos, when this release has them
[ -f "$R/data/logo/Logo3DGameTitle_00.bin" ] && export SAVAGEWIND_LOGO_TEX="$R/data/logo/Logo3DGameTitle_00.bin"
[ -f "$R/data/logo/Logo2D_00.bin" ] && export SAVAGEWIND_LOGO2D_TEX="$R/data/logo/Logo2D_00.bin"
[ -f "$R/data/overlay/Pack/Title.pack" ] && export SAVAGEWIND_ROMFS_OVERLAY="$R/data/overlay"
export LD_LIBRARY_PATH="$R/bin/deps/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
# the log never has the room key or the address (a log can be sent with a bug report)
echo "[kairi] env: $(env | grep -E '^(SAVAGEWIND_|SORA_)' | sed -e 's/^\(SAVAGEWIND_SORA_NET_KEY=\).*/\1<set>/' -e 's/^\(SAVAGEWIND_SORA_NET_PEERS=\).*/\1<1 friend>/' | tr '\n' ' ')" >> "$LOGS/last.log"
cd "$SW" || say "Cannot open $SW."
exec "$EXE" extracted --no-launch-flags >> "$LOGS/last.log" 2>&1
