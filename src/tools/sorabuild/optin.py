"""optin (s292 melty26): turn an opt-in sorabuild step ON in ONE package, leaving the repo's default targets + manifests as
they are (GitHub's release stays byte-identical; the Melty package of 0.2.6 takes the friend's horse data).

An opt-in step (sb.Step(..., opt=<key>): exists only when the build config has <key> true) keeps its own target list and,
here, its own manifest entries (the size + sha256 of each file it makes from the 1.9.0 romfs):
  nethorse: nethorse/targets.txt + nethorse/manifest_entries.json   (67 files since s292 mane, steps/nethorse.py)

  python -E -P optin.py entries <key> --data <built data dir>            writes <key>'s manifest_entries.json from a data folder
                                                                         that a build WITH the step made (every target there)
  python -E -P optin.py entries <key> --data <built data dir> --check    exit 1 when the committed file is not that folder's
  python -E -P optin.py stage <key> [<key> ...] --tools <staged tools/sorabuild>
                                                                         in a package's COPY of tools/sorabuild: targets.txt gets
                                                                         the step's lines, manifest.thispc.json its entries (the
                                                                         build id computed again, verify.py's formula)
mkzip.py --optin <key> calls stage() on the release folder it packs, and writes data.optin = [<key>...] into manifest.json;
melty-setup/build.py then sets those config keys true (its install_config.json), so sorabuild `all` runs the step and verify
--expect checks its files with the rest. The repo's own targets.txt / manifest.thispc.json are never written by this tool.
A stage refuses: an unknown key, entries that are not exactly the step's targets, a target already in the base list or
manifest (the step is ON in the repo already: nothing to stage), a staged folder that was staged before.
"""
import argparse
import hashlib
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
OPTIN = {"nethorse": {"targets": "nethorse/targets.txt", "entries": "nethorse/manifest_entries.json"}}
STAGED = "optin.staged.txt"  # (in a staged tools/sorabuild: the keys staged there, one per line; a second stage is refused)


def sha256(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def read_targets(path):
    """[(rel, group)] of a targets file (verify.py's format: '<rel> <group>', # comments)"""
    out = []
    with open(path, encoding="utf-8") as f:
        for ln in f:
            ln = ln.split("#", 1)[0].strip()
            if ln:
                rel, grp = ln.split()
                out.append((rel, grp))
    return out


def build_id(files):
    """verify.py's build id: the first 16 hex of the sha256 of '<rel> <size> <sha256>\\n' over the sorted files"""
    lines = "".join("%s %d %s\n" % (r, files[r]["size"], files[r]["sha256"]) for r in sorted(files))
    return hashlib.sha256(lines.encode()).hexdigest()[:16]


def spec(key, tools=HERE):
    if key not in OPTIN:
        raise SystemExit("optin: unknown key %r (known: %s)" % (key, ", ".join(sorted(OPTIN))))
    return os.path.join(tools, OPTIN[key]["targets"]), os.path.join(tools, OPTIN[key]["entries"])


def load_entries(key, tools=HERE):
    """{rel: {size, sha256}} of the key's committed entries, checked against its targets (exactly the same files)"""
    tp, ep = spec(key, tools)
    want = {rel for rel, grp in read_targets(tp)}
    with open(ep, encoding="utf-8") as f:
        e = json.load(f)
    files = e.get("files") if isinstance(e, dict) else None
    if not isinstance(files, dict) or set(files) != want:
        raise SystemExit("optin: %s does not list exactly the %d files of %s (missing %s, extra %s)" % (
            ep, len(want), tp, sorted(want - set(files or {}))[:3], sorted(set(files or {}) - want)[:3]))
    for rel, v in files.items():
        if not (isinstance(v, dict) and isinstance(v.get("size"), int) and isinstance(v.get("sha256"), str) and len(v["sha256"]) == 64):
            raise SystemExit("optin: %s: bad entry %s" % (ep, rel))
    return files


def entries_of(key, data, tools=HERE):
    """{rel: {size, sha256}} of the key's targets in a built data folder (every one must be there)"""
    tp, _ = spec(key, tools)
    files, missing = {}, []
    for rel, grp in read_targets(tp):
        p = os.path.join(data, rel)
        if not os.path.isfile(p):
            missing.append(rel)
            continue
        files[rel] = {"size": os.path.getsize(p), "sha256": sha256(p)}
    if missing:
        raise SystemExit("optin: %s lacks %d of the %s files (%s ...): build it with config \"%s\": true first" % (
            data, len(missing), key, missing[0], key))
    return files


def entries_text(key, files):
    return json.dumps({"key": key, "note": "generated by tools/sorabuild/optin.py entries %s --data <a build with the step>; "
                       "do not edit by hand (--check)" % key, "files": files}, indent=1, sort_keys=True) + "\n"


def merged(manifest, keys, tools=HERE):
    """a manifest dict (build_id + files) with the keys' entries added; refuses a file the manifest has already"""
    files = dict(manifest["files"])
    for key in keys:
        add = load_entries(key, tools)
        dup = sorted(set(add) & set(files))
        if dup:
            raise SystemExit("optin: %s is in the base manifest already (%s ...): the step is ON there, nothing to stage" % (key, dup[0]))
        files.update(add)
    return {"build_id": build_id(files), "files": files}


def stage(keys, staged, tools=HERE, manifest="manifest.thispc.json"):
    """in a package's copy of tools/sorabuild (staged): targets.txt + the keys' lines, manifest (default
    manifest.thispc.json; Linux package_linux.sh passes manifest.deck.json) + their entries.
    The entries / targets come from `tools` (the repo's). -> (old build id, new build id)"""
    keys = list(dict.fromkeys(keys))
    if not keys:
        raise SystemExit("optin: no key to stage")
    if manifest not in ("manifest.thispc.json", "manifest.deck.json"):
        raise SystemExit("optin: unknown manifest %r" % (manifest,))
    if os.path.exists(os.path.join(staged, STAGED)):
        raise SystemExit("optin: %s was staged already" % staged)
    if os.path.normcase(os.path.realpath(staged)) == os.path.normcase(os.path.realpath(tools)):
        raise SystemExit("optin: %s is the repo's tools/sorabuild: stage a package's copy only" % staged)
    tpath, mpath = os.path.join(staged, "targets.txt"), os.path.join(staged, manifest)
    base = {rel for rel, grp in read_targets(tpath)}
    with open(mpath, encoding="utf-8") as f:
        man = json.load(f)
    new = merged(man, keys, tools)
    add_lines = []
    for key in keys:
        tp, _ = spec(key, tools)
        t = read_targets(tp)
        dup = sorted({rel for rel, grp in t} & base)
        if dup:
            raise SystemExit("optin: %s is in the base targets.txt already (%s ...)" % (key, dup[0]))
        add_lines.append("# (optin.py stage %s: the opt-in step's targets, %s)\n" % (key, OPTIN[key]["targets"]))
        add_lines += ["%s %s\n" % (rel, grp) for rel, grp in t]
    with open(tpath, encoding="utf-8", newline="") as f:
        old_t = f.read()
    if old_t and not old_t.endswith("\n"):
        old_t += "\n"
    with open(tpath, "w", encoding="utf-8", newline="\n") as f:
        f.write(old_t + "".join(add_lines))
    with open(mpath, "w", encoding="utf-8", newline="\n") as f:
        json.dump(new, f, indent=1, sort_keys=True)
    with open(os.path.join(staged, STAGED), "w", encoding="utf-8", newline="\n") as f:
        f.write("".join(k + "\n" for k in keys))
    return man.get("build_id"), new["build_id"]


def main(argv=None):
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    e = sub.add_parser("entries")
    e.add_argument("key")
    e.add_argument("--data", required=True)
    e.add_argument("--check", action="store_true")
    s = sub.add_parser("stage")
    s.add_argument("keys", nargs="+")
    s.add_argument("--tools", required=True)
    s.add_argument("--manifest", default="manifest.thispc.json", choices=("manifest.thispc.json", "manifest.deck.json"))
    a = ap.parse_args(argv)
    if a.cmd == "entries":
        files = entries_of(a.key, a.data)
        txt = entries_text(a.key, files)
        _, ep = spec(a.key)
        if a.check:
            try:
                with open(ep, encoding="utf-8") as f:
                    have = f.read()
            except OSError:
                have = None
            ok = have == txt
            print("optin entries %s: %s (%d files of %s)" % (a.key, "SAME" if ok else "DIFFERENT", len(files), a.data))
            return 0 if ok else 1
        with open(ep, "w", encoding="utf-8", newline="\n") as f:
            f.write(txt)
        print("optin entries %s: wrote %s (%d files)" % (a.key, ep, len(files)))
        return 0
    old, new = stage(a.keys, a.tools, manifest=a.manifest)
    print("optin stage %s: %s (%s: data build id %s -> %s)" % (",".join(a.keys), a.tools, a.manifest, old, new))
    return 0


if __name__ == "__main__":
    sys.exit(main())
