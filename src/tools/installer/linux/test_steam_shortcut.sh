#!/bin/sh
# (s311 deckshortcut) host test of steam_shortcut.sh / steam_shortcut.py on scratch Steam folders: no Steam, no game.
#   sh tools/installer/linux/test_steam_shortcut.sh [<a real shortcuts.vdf to try a COPY of>]
# pgrep and steam are stubs on PATH (a flag file = "Steam runs"). Runs on Linux and under Git's bash on Windows.
H=$(dirname "$(readlink -f "$0")")
REAL=${1:-}
T=$(mktemp -d "${TMPDIR:-/tmp}/kss.XXXXXX") || exit 1
trap 'rm -rf "$T"' EXIT
case "$T" in [A-Za-z]:*) command -v cygpath >/dev/null 2>&1 && T=$(cygpath -u "$T");; esac
PY=${KAIRI_PY:-python3}
fail=0; n=0
ck() { n=$((n + 1)); if [ "$2" = "$3" ]; then echo "OK   $1"; else echo "FAIL $1: got '$2' want '$3'"; fail=$((fail + 1)); fi; }
sha() { "$PY" -I -c 'import hashlib,sys; print(hashlib.sha256(open(sys.argv[1],"rb").read()).hexdigest())' "$1"; }
lst() { "$PY" -I -B "$H/steam_shortcut.py" list "$1" | tr -d '\r' | cut -f2,3 | tr '\t\n' ':;'; }

# stubs: pgrep -x steam / -f -gamepadui answer from flag files; steam -shutdown drops the "runs" flag
mkdir -p "$T/zbin"
cat > "$T/zbin/pgrep" <<EOF
#!/bin/sh
case "\$*" in *gamepadui*) [ -f "$T/gamemode" ];; *steam*) [ -f "$T/running" ];; *) exit 1;; esac
EOF
cat > "$T/zbin/steam" <<EOF
#!/bin/sh
[ "\$1" = "-shutdown" ] && rm -f "$T/running"
echo "\$*" >> "$T/steam_calls"
EOF
chmod +x "$T/zbin/pgrep" "$T/zbin/steam"
export PATH="$T/zbin:$PATH"

# install folders: multiplayer (kairi.sh + kairi-mp.sh, a space in the path) and solo (kairi.sh only)
MP="$T/Legend Of Kairi"; SO="$T/solo"
mkdir -p "$MP" "$SO"
for f in "$MP/kairi.sh" "$MP/kairi-mp.sh" "$SO/kairi.sh"; do echo '#!/bin/sh' > "$f"; done
cp "$H/steam_shortcut.sh" "$H/steam_shortcut.py" "$MP/"
S="$MP/steam_shortcut.sh"

# a Steam folder with two accounts (+ userdata/0, never touched) and foreign entries, as Steam writes them
mkst() {  # $1 = steam dir; writes accounts 111 (two foreign entries) and 222 (no shortcuts.vdf yet)
    mkdir -p "$1/userdata/111/config" "$1/userdata/222/config" "$1/userdata/0/config"
    "$PY" -I - "$1/userdata/111/config/shortcuts.vdf" <<'PYEOF'
import struct, sys
def kv(t, k, v):
    o = bytes([t]) + k.encode() + b"\0"
    if t == 0: return o + v + b"\x08"
    if t == 1: return o + v + b"\0"
    return o + struct.pack("<I", v)
def ent(i, name, exe, last):
    return kv(0, str(i), kv(2, "appid", 0x80001234 + i) + kv(1, "AppName", name) + kv(1, "Exe", exe)
              + kv(1, "StartDir", b'"/x/"') + kv(2, "LastPlayTime", last) + kv(1, "sortas", b"") + kv(0, "tags", kv(1, "0", b"fav")))
body = ent(0, b"Sora in BotW", b'"/opt/Kairi/kairi.sh"', 7) + ent(1, b"Legend of Kairi (0.3.0 test)", b'"/opt/K311/LegendOfKairi/kairi-mp.sh"', 9)
open(sys.argv[1], "wb").write(kv(0, "shortcuts", body) + b"\x08")
PYEOF
    echo junk > "$1/userdata/0/config/shortcuts.vdf"
}
ST="$T/steam"; mkst "$ST"
V1="$ST/userdata/111/config/shortcuts.vdf"; V2="$ST/userdata/222/config/shortcuts.vdf"
h1=$(sha "$V1"); h0=$(sha "$ST/userdata/0/config/shortcuts.vdf")
ck "foreign file reads" "$(lst "$V1")" "-:Sora in BotW;-:Legend of Kairi (0.3.0 test);"

# 1. Steam runs, no tty, no --close-steam: refused, nothing written
touch "$T/running"
sh "$S" --steam-dir "$ST" < /dev/null > "$T/o1" 2>&1; ck "refuse while Steam runs: rc" $? 1
grep -q "Steam is running" "$T/o1" && ck "refuse message" y y || ck "refuse message" n y
ck "refuse: file untouched" "$(sha "$V1")" "$h1"
[ -e "$V2" ] && ck "refuse: no new file" made none || ck "refuse: no new file" none none
# 1b. Game Mode + --close-steam: refused (closing Steam there ends the session), steam never called
touch "$T/gamemode"
sh "$S" --steam-dir "$ST" --close-steam < /dev/null > "$T/o1b" 2>&1; ck "Game Mode close refused: rc" $? 1
grep -q "Desktop Mode" "$T/o1b" && ck "Game Mode message" y y || ck "Game Mode message" n y
[ -f "$T/steam_calls" ] && ck "Game Mode: steam not called" called none || ck "Game Mode: steam not called" none none
rm -f "$T/gamemode"
# 2. --dry while Steam runs: allowed, writes nothing
sh "$S" --steam-dir "$ST" --dry < /dev/null > "$T/o2" 2>&1; ck "dry rc" $? 0
ck "dry: file untouched" "$(sha "$V1")" "$h1"
[ -e "$V2" ] && ck "dry: no new file" made none || ck "dry: no new file" none none
ls "$ST/userdata/111/config" | grep -q pre-kairi && ck "dry: no backup" made none || ck "dry: no backup" none none
# 3. --close-steam: steam -shutdown is called, then the add runs for both accounts (never userdata/0)
sh "$S" --steam-dir "$ST" --close-steam < /dev/null > "$T/o3" 2>&1; ck "add rc" $? 0
ck "steam -shutdown called" "$(cat "$T/steam_calls" 2>/dev/null)" "-shutdown"
ck "account 111 entries" "$(lst "$V1")" "-:Sora in BotW;-:Legend of Kairi (0.3.0 test);ours:Legend of Kairi;ours:Legend of Kairi Multiplayer;"
ck "account 222 new file" "$(lst "$V2")" "ours:Legend of Kairi;ours:Legend of Kairi Multiplayer;"
ck "userdata/0 untouched" "$(sha "$ST/userdata/0/config/shortcuts.vdf")" "$h0"
B1=$(ls "$ST/userdata/111/config/" | grep '^shortcuts.vdf.pre-kairi-' | head -n 1)
ck "backup of 111 = the old file" "$(sha "$ST/userdata/111/config/$B1")" "$h1"
ck "no backup for a new file" "$(ls "$ST/userdata/222/config/" | grep -c pre-kairi)" 0
# old bytes kept: the new file starts with the old one minus its two closing 0x08
"$PY" -I - "$ST/userdata/111/config/$B1" "$V1" <<'PYEOF' > "$T/pref"
import sys
a = open(sys.argv[1], "rb").read(); b = open(sys.argv[2], "rb").read()
print("prefix" if b.startswith(a[:-2]) and b.endswith(b"\x08\x08") else "differs")
PYEOF
ck "old entries kept byte for byte" "$(cat "$T/pref")" prefix
# appid = crc32(Exe + AppName) | 0x80000000, Exe quoted, StartDir = the folder + /, no launch options
"$PY" -I - "$H" "$V1" <<'PYEOF' > "$T/ids"
import sys, zlib
sys.path.insert(0, sys.argv[1]); import steam_shortcut as s
top, sc = s.load(sys.argv[2])
for _, _, e in sc:
    if not s.is_ours(e): continue
    exe = s.text(s.field(e, "Exe")); nm = s.text(s.field(e, "AppName"))
    ok = s.field(e, "appid") == (zlib.crc32((exe + nm).encode()) | 0x80000000) and exe.startswith('"') and exe.endswith('"')
    ok = ok and s.text(s.field(e, "StartDir")) == '"' + s.unq(exe).rsplit("/", 1)[0] + '/"' and s.text(s.field(e, "LaunchOptions")) == ""
    print(nm, "ok" if ok else "BAD")
PYEOF
ck "appid / Exe / StartDir" "$(tr -d '\r' < "$T/ids" | tr '\n' ';')" "Legend of Kairi ok;Legend of Kairi Multiplayer ok;"
grep -q "Legend Of Kairi/kairi-mp.sh" "$V1" && ck "path with a space kept" y y || ck "path with a space kept" n y
# 4. again: no duplicate, no new backup, file unchanged
h1b=$(sha "$V1")
sh "$S" --steam-dir "$ST" < /dev/null > "$T/o4" 2>&1; ck "second add rc" $? 0
ck "no duplicate" "$(sha "$V1")" "$h1b"
ck "no second backup" "$(ls "$ST/userdata/111/config/" | grep -c pre-kairi)" 1
grep -q "already there: Legend of Kairi Multiplayer" "$T/o4" && ck "says already there" y y || ck "says already there" n y
# 5. the same entries from ANOTHER folder: not added twice (asks for --undo first)
sh "$S" --steam-dir "$ST" --install-dir "$SO" --user 111 < /dev/null > "$T/o5" 2>&1
ck "other folder: unchanged" "$(sha "$V1")" "$h1b"
grep -q "for another folder" "$T/o5" && ck "other folder message" y y || ck "other folder message" n y
# 6. Steam adds a foreign entry AFTER ours (and writes its own fields into ours): undo keeps it and renumbers
"$PY" -I - "$H" "$V1" <<'PYEOF'
import sys
sys.path.insert(0, sys.argv[1]); import steam_shortcut as s
top, sc = s.load(sys.argv[2])
for _, _, e in sc:
    if s.is_ours(e): e.append((1, "sortas", b""))
sc.append((0, str(len(sc)), [(2, "appid", 0x80005555), (1, "AppName", b"Later game"), (1, "Exe", b'"/opt/later"')]))
s.write(sys.argv[2], s.dump(top))
PYEOF
sh "$S" --steam-dir "$ST" --undo < /dev/null > "$T/o6" 2>&1; ck "undo rc" $? 0
ck "undo keeps foreign + later" "$(lst "$V1")" "-:Sora in BotW;-:Legend of Kairi (0.3.0 test);-:Later game;"
"$PY" -I -B "$H/steam_shortcut.py" list "$V1" | tr -d '\r' | cut -f1 | tr '\n' ',' > "$T/idx"
ck "undo renumbers 0..n-1" "$(cat "$T/idx")" "0,1,2,"
ck "undo on the new file: empty list" "$(lst "$V2")" ""
# 7. undo again: nothing to do, no new backup
c=$(ls "$ST/userdata/111/config/" | grep -c pre-kairi)
sh "$S" --steam-dir "$ST" --undo < /dev/null > "$T/o7" 2>&1; ck "second undo rc" $? 0
ck "second undo: no backup" "$(ls "$ST/userdata/111/config/" | grep -c pre-kairi)" "$c"
# 8. add then undo on an untouched file = the very same bytes again
ST2="$T/steam2"; mkst "$ST2"; W="$ST2/userdata/111/config/shortcuts.vdf"; hw=$(sha "$W")
sh "$S" --steam-dir "$ST2" --user 111 < /dev/null > /dev/null 2>&1
sh "$S" --steam-dir "$ST2" --user 111 --undo < /dev/null > /dev/null 2>&1
ck "add + undo = original bytes" "$(sha "$W")" "$hw"
[ -e "$ST2/userdata/222/config/shortcuts.vdf" ] && ck "--user 111 leaves 222 alone" touched alone || ck "--user 111 leaves 222 alone" alone alone
# 9. solo package: one entry; --autocontinue sets the launch options (tests only)
ST3="$T/steam3"; mkst "$ST3"; cp "$H/steam_shortcut.sh" "$H/steam_shortcut.py" "$SO/"
sh "$SO/steam_shortcut.sh" --steam-dir "$ST3" --user 111 --autocontinue < /dev/null > /dev/null 2>&1
ck "solo: one entry" "$(lst "$ST3/userdata/111/config/shortcuts.vdf")" "-:Sora in BotW;-:Legend of Kairi (0.3.0 test);ours:Legend of Kairi;"
grep -q "KAIRI_TEST_AUTOCONTINUE=1 %command%" "$ST3/userdata/111/config/shortcuts.vdf" && ck "--autocontinue launch options" y y || ck "--autocontinue launch options" n y
grep -q "AUTOCONTINUE" "$V2" && ck "default: no launch options" found none || ck "default: no launch options" none none
# 10. a broken file is refused untouched; no account / no kairi.sh are refused
ST4="$T/steam4"; mkdir -p "$ST4/userdata/333/config"; printf '\000shortcuts\000\002x' > "$ST4/userdata/333/config/shortcuts.vdf"; hb=$(sha "$ST4/userdata/333/config/shortcuts.vdf")
sh "$S" --steam-dir "$ST4" < /dev/null > "$T/o10" 2>&1; ck "broken file rc" $? 1
ck "broken file untouched" "$(sha "$ST4/userdata/333/config/shortcuts.vdf")" "$hb"
ck "broken file: no backup" "$(ls "$ST4/userdata/333/config/" | grep -c pre-kairi)" 0
mkdir -p "$T/steam5/userdata/0"
sh "$S" --steam-dir "$T/steam5" < /dev/null > /dev/null 2>&1; ck "no account rc" $? 1
mkdir -p "$T/empty"
sh "$S" --steam-dir "$ST" --install-dir "$T/empty" < /dev/null > /dev/null 2>&1; ck "no kairi.sh rc" $? 1
# 11. a COPY of a real shortcuts.vdf (the Deck's): every old entry kept, add + undo = the same bytes
if [ -n "$REAL" ]; then
    ST6="$T/steam6"; mkdir -p "$ST6/userdata/999/config"; R6="$ST6/userdata/999/config/shortcuts.vdf"
    cp "$REAL" "$R6"; chmod u+w "$R6"; hr=$(sha "$R6"); before=$(lst "$R6")
    sh "$S" --steam-dir "$ST6" < /dev/null > "$T/o11" 2>&1; ck "real copy: add rc" $? 0
    ck "real copy: old entries + ours" "$(lst "$R6")" "${before}ours:Legend of Kairi;ours:Legend of Kairi Multiplayer;"
    sh "$S" --steam-dir "$ST6" --undo < /dev/null > /dev/null 2>&1; ck "real copy: undo rc" $? 0
    ck "real copy: add + undo = original bytes" "$(sha "$R6")" "$hr"
    ck "real copy: the source is untouched" "$(sha "$REAL")" "$(sha "$ST6/userdata/999/config/$(ls "$ST6/userdata/999/config" | grep pre-kairi | head -n 1)")"
fi
echo "test_steam_shortcut: $((n - fail))/$n passed"
[ $fail -eq 0 ]
