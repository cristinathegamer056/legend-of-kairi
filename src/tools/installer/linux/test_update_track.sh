#!/bin/bash
# (s293 twopkg) host test of update.sh's track: the release picker (its embedded python) takes only the package of the
# install's own kind, and the 0.2.x picker (the old pattern) never takes the multiplayer one. No network, no install.
#   bash tools/installer/linux/test_update_track.sh      (PY=python3 by default; on Windows: PY=python)
set -u
H=$(cd "$(dirname "$0")" && pwd)
PY=${PY:-python3}
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
fail=0
ck() { if [ "$2" = "$3" ]; then echo "OK   $1"; else echo "FAIL $1: got '$2', want '$3'"; fail=1; fi; }
# the picker = the python between "read -r NAME URL SIGURL" and its EOF
sed -n '/read -r NAME URL SIGURL/,/^EOF$/p' "$H/update.sh" | sed '1d;$d' > "$T/pick.py"
[ -s "$T/pick.py" ] || { echo "FAIL: no picker found in update.sh"; exit 1; }
P=https://github.com/tvllerr/legend-of-kairi/releases/download/
a() { printf '{"name": "%s", "browser_download_url": "%s%s"}, {"name": "%s.sig", "browser_download_url": "%s%s.sig"}' "$1" "$P" "$1" "$1" "$P" "$1"; }
cat > "$T/rel.json" <<EOF
[{"tag_name": "v0.3.1-alpha", "assets": [$(a Legend-of-Kairi-0.3.1-alpha-linux-x86_64.tar.gz)]},
 {"tag_name": "v0.3.0-alpha", "assets": [$(a Legend-of-Kairi-0.3.0-alpha-linux-x86_64-multiplayer.tar.gz), $(a Legend-of-Kairi-0.3.0-alpha-linux-x86_64.tar.gz)]},
 {"tag_name": "v0.2.5-alpha", "assets": [$(a Legend-of-Kairi-0.2.5-alpha-linux-x86_64.tar.gz)]}]
EOF
ck "single-player install takes the newest single-player package" "$("$PY" -I -B "$T/pick.py" "$T/rel.json" "$P" "" | cut -d' ' -f1)" Legend-of-Kairi-0.3.1-alpha-linux-x86_64.tar.gz
ck "multiplayer install skips the single-player-only 0.3.1" "$("$PY" -I -B "$T/pick.py" "$T/rel.json" "$P" "-multiplayer" | cut -d' ' -f1)" Legend-of-Kairi-0.3.0-alpha-linux-x86_64-multiplayer.tar.gz
# the 0.2.x update.sh's own pattern (released code: it must never take the multiplayer package)
"$PY" - <<'EOF' && echo "OK   the 0.2.x pattern never takes the -multiplayer name" || { echo "FAIL the 0.2.x pattern takes the -multiplayer name"; fail=1; }
import re, sys
old = r"Legend-of-Kairi-[0-9A-Za-z.+-]+-linux-x86_64\.tar\.gz"
sys.exit(0 if re.fullmatch(old, "Legend-of-Kairi-0.3.0-alpha-linux-x86_64.tar.gz")
         and not re.fullmatch(old, "Legend-of-Kairi-0.3.0-alpha-linux-x86_64-multiplayer.tar.gz") else 1)
EOF
# the version out of each name (update.sh's own two ${NEW%...} lines)
for SUF in "" -multiplayer; do
    NAME=Legend-of-Kairi-0.3.0-alpha-linux-x86_64$SUF.tar.gz
    NEW=${NAME#Legend-of-Kairi-}; NEW=${NEW%-linux-x86_64$SUF.tar.gz}
    ck "version from $NAME" "$NEW" 0.3.0-alpha
done
grep -q 'NEW=${NEW%-linux-x86_64$SUF.tar.gz}' "$H/update.sh" && grep -q 'NEW=${NEW%-linux-x86_64$FSUF.tar.gz}' "$H/update.sh" \
    && echo "OK   update.sh strips the suffix of the kind" || { echo "FAIL update.sh suffix lines changed"; fail=1; }
# install.sh: kairi-mp.sh copied only for the multiplayer package, removed by the single-player one
grep -q '\[ \$MP = 1 \] && FILES="\$FILES kairi-mp.sh"' "$H/install.sh" && grep -q 'rm -f "\$ROOT/kairi-mp.sh"' "$H/install.sh" \
    && echo "OK   install.sh: kairi-mp.sh only in the multiplayer package" || { echo "FAIL install.sh kairi-mp.sh lines"; fail=1; }
[ $fail = 0 ] && echo "test_update_track: OK" || echo "test_update_track: FAILED"
exit $fail
