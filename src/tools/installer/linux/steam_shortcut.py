#!/usr/bin/env python3
# (s311 deckshortcut) Legend of Kairi: add / remove its Non-Steam entries in ONE Steam shortcuts.vdf (binary KeyValues).
# Called by steam_shortcut.sh (which finds the file(s), refuses while Steam runs and makes the backup); usable on its own:
#   steam_shortcut.py add  <shortcuts.vdf> <install dir> [--launch-options TEXT] [--dry]
#   steam_shortcut.py undo <shortcuts.vdf> [--dry]
#   steam_shortcut.py list <shortcuts.vdf>
# Exit: 0 = the file was changed (or would be, with --dry), 3 = nothing to do, 1 = refused / error (file untouched).
# Every entry that is not ours is kept byte for byte (the file must round-trip exactly before it is touched). Ours =
# AppName "Legend of Kairi" or "Legend of Kairi Multiplayer" AND Exe = .../kairi.sh or .../kairi-mp.sh (so "Sora in BotW"
# or a hand-made "Legend of Kairi (0.3.0 test)" entry is never removed). appid = crc32(Exe + AppName) | 0x80000000, the
# id Steam gives a Non-Steam shortcut (s311 addshortcut.py, launched fine from Game Mode).
import os, struct, sys, zlib

SOLO = ("Legend of Kairi", "kairi.sh")
MULTI = ("Legend of Kairi Multiplayer", "kairi-mp.sh")
OURS = {SOLO[0]: SOLO[1], MULTI[0]: MULTI[1]}


def parse_map(b, i):
    d = []
    while True:
        if i >= len(b):
            raise ValueError("file ends inside a map")
        t = b[i]; i += 1
        if t == 8:
            return d, i
        j = b.index(b"\0", i); k = b[i:j].decode("utf-8", "surrogateescape"); i = j + 1
        if t == 0:
            v, i = parse_map(b, i)
        elif t == 1:
            j = b.index(b"\0", i); v = b[i:j]; i = j + 1
        elif t == 2:
            v = struct.unpack_from("<I", b, i)[0]; i += 4
        else:
            raise ValueError("unknown value type %d at byte %d" % (t, i - 1))
        d.append((t, k, v))


def ser_map(d):
    o = bytearray()
    for t, k, v in d:
        o += bytes([t]) + k.encode("utf-8", "surrogateescape") + b"\0"
        if t == 0: o += ser_map(v)
        elif t == 1: o += v + b"\0"
        else: o += struct.pack("<I", v)
    o += b"\x08"
    return bytes(o)


def load(p):
    """-> (top list, shortcuts list). A missing or empty file = a new empty one (Steam writes this when it has none)."""
    b = open(p, "rb").read() if os.path.exists(p) else b""
    if not b:
        sc = []
        return [(0, "shortcuts", sc)], sc
    top, end = parse_map(b, 0)  # the file = one map {"shortcuts": {...}} whose own end mark is the file's last 0x08
    if end != len(b):
        raise ValueError("trailing bytes after the shortcuts map (%d of %d)" % (end, len(b)))
    if dump(top) != b:
        raise ValueError("round trip differs: refusing to touch this file")
    if len(top) != 1 or top[0][0] != 0 or top[0][1].lower() != "shortcuts":
        raise ValueError("not a shortcuts.vdf (top key %r)" % (top[0][1] if top else None,))
    return top, top[0][2]


def dump(top):
    return ser_map(top)


def field(e, name):
    for t, k, v in e:
        if k.lower() == name.lower():
            return v
    return None


def text(v):
    return v.decode("utf-8", "surrogateescape") if isinstance(v, bytes) else ""


def unq(s):
    s = s.strip()
    return s[1:-1] if len(s) >= 2 and s[0] == '"' and s[-1] == '"' else s


def is_ours(e):
    name = text(field(e, "AppName") or field(e, "appname"))
    exe = unq(text(field(e, "Exe")))
    return name in OURS and exe.rsplit("/", 1)[-1] == OURS[name]


def appid_of(exe_q, name):
    return (zlib.crc32((exe_q + name).encode("utf-8")) | 0x80000000) & 0xFFFFFFFF


def entry(name, exe_q, start_q, launch):
    return [(2, "appid", appid_of(exe_q, name)), (1, "AppName", name.encode()), (1, "Exe", exe_q.encode()),
            (1, "StartDir", start_q.encode()), (1, "icon", b""), (1, "ShortcutPath", b""),
            (1, "LaunchOptions", launch.encode()), (2, "IsHidden", 0), (2, "AllowDesktopConfig", 1),
            (2, "AllowOverlay", 1), (2, "OpenVR", 0), (2, "Devkit", 0), (1, "DevkitGameID", b""),
            (2, "DevkitOverrideAppID", 0), (2, "LastPlayTime", 0), (1, "FlatpakAppID", b""), (0, "tags", [])]


def renumber(sc):
    for n, (t, k, v) in enumerate(sc):
        sc[n] = (t, str(n), v)


def write(p, data):
    tmp = p + ".kairi-tmp"
    with open(tmp, "wb") as f:
        f.write(data)
    os.replace(tmp, p)


def main(argv):
    if len(argv) < 2 or argv[0] not in ("add", "undo", "list"):
        print(__doc__ or "usage: steam_shortcut.py add|undo|list <shortcuts.vdf> ...", file=sys.stderr)
        return 1
    cmd, p = argv[0], argv[1]
    dry = "--dry" in argv
    launch = ""
    if "--launch-options" in argv:
        launch = argv[argv.index("--launch-options") + 1]
    try:
        top, sc = load(p)
    except (ValueError, IndexError, struct.error) as e:
        print("steam_shortcut: %s: %s" % (p, e), file=sys.stderr)
        return 1
    if cmd == "list":
        for _, idx, e in sc:
            print("%s\t%s\t%s\t%s" % (idx, "ours" if is_ours(e) else "-", text(field(e, "AppName") or field(e, "appname")),
                                      text(field(e, "Exe"))))
        return 0
    old = dump(top)
    if cmd == "add":
        inst = argv[2].rstrip("/") if len(argv) > 2 else ""
        if not (inst.startswith("/") or os.path.isabs(inst)):  # (isabs: the Windows host test gets D:/ paths)
            print("steam_shortcut: the install folder must be a full path (got %r)" % inst, file=sys.stderr)
            return 1
        added = 0
        for name, script in (SOLO, MULTI):
            exe = inst + "/" + script
            if not os.path.isfile(exe):
                continue  # the solo package has no kairi-mp.sh
            exe_q = '"%s"' % exe
            same = [e for _, _, e in sc if unq(text(field(e, "Exe"))) == exe]
            mine = [e for _, _, e in sc if is_ours(e) and text(field(e, "AppName") or field(e, "appname")) == name]
            if same:
                print("already there: %s (%s)" % (text(field(same[0], "AppName") or field(same[0], "appname")), exe))
                continue
            if mine:
                print("already there: %s, for another folder (%s). Run steam_shortcut.sh --undo first to move it."
                      % (name, unq(text(field(mine[0], "Exe")))))
                continue
            sc.append((0, str(len(sc)), entry(name, exe_q, '"%s/"' % inst, launch)))
            print("add: %s -> %s (appid %d)" % (name, exe_q, appid_of(exe_q, name)))
            added += 1
        if not added:
            return 3
        new = dump(top)
        if old and not new.startswith(old[:-2]):
            print("steam_shortcut: the old entries would not stay as they are: refusing", file=sys.stderr)
            return 1
    else:
        keep = [x for x in sc if not is_ours(x[2])]
        gone = len(sc) - len(keep)
        if not gone:
            print("nothing to remove (no Legend of Kairi entry made by this script)")
            return 3
        for _, _, e in sc:
            if is_ours(e):
                print("remove: %s (%s)" % (text(field(e, "AppName") or field(e, "appname")), text(field(e, "Exe"))))
        sc[:] = keep
        renumber(sc)
        new = dump(top)
    load_check, _ = parse_map(new, 0)
    if dump(load_check) != new:
        print("steam_shortcut: the new file does not read back: refusing", file=sys.stderr)
        return 1
    print("entries %d -> %d, bytes %d -> %d%s" % (len(parse_map(old, 0)[0][0][2]) if old else 0, len(sc), len(old) if os.path.exists(p) else 0,
                                                  len(new), " (dry run: not written)" if dry else ""))
    if not dry:
        write(p, new)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
