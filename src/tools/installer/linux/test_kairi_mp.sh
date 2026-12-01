#!/bin/sh
# (s292 mp1b) host test of kairi-mp.sh's settings helpers (peer_ok, key_ok, make_key, cfg_write / cfg_get): no game, no socket.
#   sh tools/installer/linux/test_kairi_mp.sh
H=$(dirname "$(readlink -f "$0")")
T=$(mktemp -d "${TMPDIR:-/tmp}/kmp.XXXXXX") || exit 1
trap 'rm -rf "$T"' EXIT
# (s308) a Windows-style TMPDIR (D:/...) gives T a drive-letter colon, which splits PATH="$T/zbin:$PATH" below (the zenity stub was not found);
# convert it to the msys form. No-op on Linux (no cygpath).
case "$T" in [A-Za-z]:*) command -v cygpath >/dev/null 2>&1 && T=$(cygpath -u "$T");; esac
# only the functions: everything above the first "if [ "$1" = "--setup" ]"
sed -n '1,/^if \[ "\$1" = "--setup" \]/p' "$H/kairi-mp.sh" | sed '$d' | sed -e 's|^R=.*|R="$T"|' > "$T/f.sh"
. "$T/f.sh"
fail=0
ck() { if [ "$2" = "$3" ]; then echo "OK   $1"; else echo "FAIL $1: got '$2' want '$3'"; fail=$((fail + 1)); fi; }
ck "peer plain" "$(peer_ok 100.101.102.103)" "100.101.102.103:7790"
ck "peer port" "$(peer_ok 100.1.2.3:7791)" "100.1.2.3:7791"
ck "peer leading 0" "$(peer_ok 100.001.002.003)" "100.1.2.3:7790"
# (s307 q5) MagicDNS names are allowed since neon 5cf8e65c: my-pc is a good peer now; my_pc / -my-pc / a..b are not
ck "peer MagicDNS short" "$(peer_ok my-pc)" "my-pc:7790"
ck "peer MagicDNS full + port" "$(peer_ok my-pc.tail1234.ts.net:7795)" "my-pc.tail1234.ts.net:7795"
for bad in my_pc -my-pc a..b 1.2.31.2.3.256 1.2.3.4:0 1.2.3.4:70000 127.0.0.1 0.1.2.3 239.1.1.1 "1.2.3.4:" fd7a:115c::1 "1.2.3.4 5.6.7.8" ""; do
    ck "peer refused '$bad'" "$(peer_ok "$bad")" ""
done
key_ok "my room.key-1_x 2" && ck "key ok" y y || ck "key ok" n y
for bad in "" short "$(printf 'x%.0s' $(seq 65))" 'bad"quote' 'pct%key%x' 'amp&key&x' 'semi;colon;x'; do
    key_ok "$bad" && ck "key refused '$bad'" accepted refused || ck "key refused '$bad'" refused refused
done
# (s293 mpsec5 "Require 12+ typed") 8..11 characters are refused now; key_warn says why
ck "key_warn 8" "$(key_warn 12345678)" "Too short: a room key needs 12 or more characters. Use m (make one)."
ck "key_warn 11" "$(key_warn 12345678901)" "Too short: a room key needs 12 or more characters. Use m (make one)."
ck "key_warn 12" "$(key_warn 123456789012)" ""
for kk in 12345678 12345678901 "short key 1"; do   # (not n: key_ok sets n)
    key_ok "$kk" && ck "under-12 key '$kk' refused" accepted refused || ck "under-12 key '$kk' refused" refused refused
done
key_ok 123456789012 && ck "12-char key accepted" y y || ck "12-char key accepted" n y
k=$(make_key)
ck "make_key no warning" "$(key_warn "$k")" ""
key_ok "$k" && echo "$k" | grep -Eq '^kairi-[a-z2-9]{4}-[a-z2-9]{4}-[a-z2-9]{4}$' && ck "make_key $k" y y || ck "make_key $k" n y
CFG="$T/multiplayer.txt"
cfg_write "100.9.8.7:7790" "two words key" && ck "cfg PEERS" "$(cfg_get PEERS)" "100.9.8.7:7790"
ck "cfg ROOMKEY" "$(cfg_get ROOMKEY)" "two words key"
# (s292 review L6) the umask 077 of cfg_write stays in its subshell: the game started after it keeps the shell's own umask
umask 022
cfg_write "100.9.8.6:7790" "umask key 12"
ck "umask after cfg_write" "$(umask)" "0022"
ck "cfg written in a subshell" "$(cfg_get ROOMKEY)" "umask key 12"
[ -e "$CFG.new" ] && ck "no .new left" left gone || ck "no .new left" gone gone
printf 'PEERS = 100.4.4.4 \r\nROOMKEY=crlf key 123 \r\n' > "$CFG"
ck "cfg CRLF + spaces PEERS" "$(peer_ok "$(cfg_get PEERS)")" "100.4.4.4:7790"
ck "cfg CRLF ROOMKEY" "$(cfg_get ROOMKEY)" "crlf key 123"
# (s292 review H1) the game's environment block (export SORA_ROOT .. LD_LIBRARY_PATH): SOLO = 0, never unset (an unset one would be
# filled with 1 by a bin/kairi_env.txt; runtime/kairi_env.h), even when the caller's environment had SOLO=1
sed -n '/^export SORA_ROOT=/,/^export LD_LIBRARY_PATH=/p' "$H/kairi-mp.sh" > "$T/env.sh"
grep -q '^export SAVAGEWIND_SORA_SOLO=0$' "$T/env.sh" && ck "SOLO=0 line" y y || ck "SOLO=0 line" n y
grep -q 'unset SAVAGEWIND_SORA_SOLO' "$H/kairi-mp.sh" && ck "no unset SOLO" found none || ck "no unset SOLO" none none
got=$(SAVAGEWIND_SORA_SOLO=1 T="$T" R="$T" PEERS=100.1.1.1:7790 ROOMKEY="room key 12" sh -c '. "$2"; . "$1"; printf "%s|%s|%s" "${SAVAGEWIND_SORA_SOLO-unset}" "$SAVAGEWIND_SORA_NET" "$SAVAGEWIND_SORA_NET_KEY"' x "$T/env.sh" "$T/f.sh")
ck "game env SOLO / NET / KEY" "$got" "0|1|room key 12"
# (s307 q5) name_ok / key_ok must not clobber a caller's n: setup_box keeps the friend's address in n, and a 18-char key
# made it write PEERS=18 (found on the Deck with a zenity stub)
n=keep; key_ok "abcdefgh-ijkl-mnop"; ck "key_ok keeps n" "$n" keep
n=keep; name_ok "DeckSora"; ck "name_ok keeps n" "$n" keep
mkdir -p "$T/zbin"
printf '#!/bin/sh\ncase " $* " in *" --entry "*) c=$(cat "$ZANS.n" 2>/dev/null || echo 0); c=$((c+1)); echo $c > "$ZANS.n"; sed -n "${c}p" "$ZANS";; esac\nexit 0\n' > "$T/zbin/zenity"
chmod +x "$T/zbin/zenity"
printf 'DeckSora\n100.101.102.103:7795\nabcdefgh-ijkl-mnop\n7795\n' > "$T/zans"
rm -f "$CFG" "$T/zans.n"
( PATH="$T/zbin:$PATH" ZANS="$T/zans" setup_box ) < /dev/null > /dev/null 2>&1
ck "setup_box PEERS" "$(cfg_get PEERS)" "100.101.102.103:7795"
ck "setup_box NETPORT" "$(cfg_get NETPORT)" "7795"
ck "setup_box ROOMKEY" "$(cfg_get ROOMKEY)" "abcdefgh-ijkl-mnop"
echo "fails: $fail"
[ "$fail" = 0 ]
