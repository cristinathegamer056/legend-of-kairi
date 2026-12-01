"""(s310 campfix) Drift guard: a file under tools/sorabuild/ours/ must not change without the data manifests.

s293's 25fe27ac changed ours/hud/camp_text.txt (Dodge Roll text keys 550 / 551) but manifest.thispc.json and manifest.deck.json
kept the OLD hashes of hud/camp_text.txt + hud/camp_seq.bin, so every fresh player data build failed its check (found s310
melty026). This test makes that loud:

  1. every file under ours/ has a FEEDS rule below (which pinned manifest entries it feeds);
  2. a plain copy (ours/hud/camp_text.txt -> hud/camp_text.txt) has exactly the ours file's size + sha256 in EVERY manifest;
  3. every file under ours/ has the size + sha256 recorded in ours_pins.json (next to the manifests); a changed / new / removed
     file fails until the manifests are rebuilt and the record is written again with --record;
  4. --record refuses while an input changed but a manifest still holds the entries recorded with the OLD input: a FEEDS "all"
     entry must differ from its recorded pin in every manifest, of an "any" list at least one entry must (an output that really
     stays the same, e.g. a comment-only camp_text edit leaves camp_seq.bin as it was: --same <rel>).

  python -E -B test_ours_pins.py                 the check (+ the in-memory self test of the rules); exit 1 on a failure
  python -E -B test_ours_pins.py --record [--same <rel>]...
                                                 after the manifests took the new outputs: write ours_pins.json again
The manifests themselves are written only by verify.py (or a targeted edit); this tool never writes them.
"""
import argparse
import copy
import fnmatch
import hashlib
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
OURS = os.path.join(HERE, "ours")
RECORD = os.path.join(HERE, "ours_pins.json")
MANIFESTS = ("manifest.thispc.json", "manifest.deck.json")

# (rel under ours/ (fnmatch, first match wins), plain copy target or None, "all" entries, "any" entries (fnmatch over the manifest))
# From the build code: steps/ours.py (camp_text copy), steps/hud.py hud_campseq (reads out/hud/camp_text.txt),
# hud/py/itempic_bake.py (PICS = ours/kb/*_pic.png), steps/fx.py fxsfx_kbown / fxsfx_kbown2 (kbownfx.py --ours: the *.wav into
# sfx.bin), steps/bakes.py alts() + SORABAKE_OURS_KB (the .skkb + .png Keyblade models in sora_model / forms / outfits models).
FEEDS = [
    ("hud/camp_text.txt", "hud/camp_text.txt", ["hud/camp_text.txt", "hud/camp_seq.bin"], []),
    ("kb/*_pic.png", None, ["hud/itempic.bin"], []),
    ("kb/*.wav", None, ["sfx/sfx.bin"], []),
    ("kb/*.skkb", None, [], ["sora_model.bin", "forms/*_model.bin", "outfits/*_model.bin"]),
    ("kb/*.png", None, [], ["sora_model.bin", "forms/*_model.bin", "outfits/*_model.bin"]),
    ("kb/alt_*.txt", None, [], ["sora_model.bin", "forms/*_model.bin", "outfits/*_model.bin"]),
    ("kb/kbsynth.py", None, [], []),   # makes the committed *.wav by hand; sorabuild never runs it
]


def sha256(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def scan_ours(root=OURS):
    """{rel (forward slashes): {size, sha256}} of every file under ours/"""
    out = {}
    for d, _, fs in os.walk(root):
        for f in fs:
            p = os.path.join(d, f)
            out[os.path.relpath(p, root).replace(os.sep, "/")] = {"size": os.path.getsize(p), "sha256": sha256(p)}
    return out


def rule(rel):
    for pat, cp, all_, any_ in FEEDS:
        if fnmatch.fnmatchcase(rel, pat):
            return cp, all_, any_
    return None


def feeds(rel, mfiles):
    """(all entries, any entries) of an ours file, the "any" patterns expanded over one manifest's files"""
    cp, all_, any_ = rule(rel)
    return list(all_), sorted(k for k in mfiles if any(fnmatch.fnmatchcase(k, p) for p in any_))


def problems(ours, mans, rec):
    """the check: ours = scan_ours(), mans = {manifest name: its "files"}, rec = the ours_pins.json dict -> [problem text]"""
    bad = []
    for rel in sorted(ours):
        if rule(rel) is None:
            bad.append("ours/%s: no FEEDS rule in test_ours_pins.py (which pinned manifest entries does it feed?)" % rel)
    for rel, cur in sorted(ours.items()):
        r = rule(rel)
        if r and r[0]:
            for mn, mf in sorted(mans.items()):
                e = mf.get(r[0])
                if e != cur:
                    bad.append("%s: %s is %s, but ours/%s (a plain copy) is %s: the manifest was not rebuilt after the ours/ change"
                               % (mn, r[0], e and "%d %s" % (e["size"], e["sha256"][:16]), rel, "%d %s" % (cur["size"], cur["sha256"][:16])))
    inp = rec.get("inputs", {})
    for rel in sorted(set(ours) | set(inp)):
        if ours.get(rel) != inp.get(rel):
            what = "new" if rel not in inp else "removed" if rel not in ours else "changed"
            bad.append("ours/%s %s since ours_pins.json: rebuild what it feeds (%s) on the PC AND the Deck, take the new hashes into %s, "
                       "then test_ours_pins.py --record" % (rel, what, ", ".join(sum(rule(rel)[1:], [])) if rule(rel) else "?",
                                                            " + ".join(MANIFESTS)))
    for mn in mans:
        if mn not in rec.get("pins", {}):
            bad.append("ours_pins.json has no pins for %s" % mn)
    return bad


def record(ours, mans, rec, same=()):
    """-> (new record, [refusal text]); refuses while a changed input's outputs still hold their recorded (old) pins"""
    bad = [p for p in problems(ours, mans, {"inputs": ours, "pins": {m: {} for m in mans}}) if "no FEEDS rule" in p or "plain copy" in p]
    old_in, old_pins = rec.get("inputs", {}), rec.get("pins", {})
    for rel in sorted(ours):
        if rel in old_in and old_in[rel] == ours[rel] or rule(rel) is None:
            continue
        for mn, mf in sorted(mans.items()):
            all_, any_ = feeds(rel, mf)
            op = old_pins.get(mn, {})
            if rel not in old_in:   # a new input: nothing to compare with yet (its outputs are pinned from here on)
                continue
            for k in all_:
                if k not in same and k in op and mf.get(k) == op[k]:
                    bad.append("%s: ours/%s changed but %s still has the hash recorded with the old file (rebuild it, or "
                               "--same %s if it really stays the same)" % (mn, rel, k, k))
            if any_ and not any(k in same or (k in op and mf.get(k) != op[k]) or k not in op for k in any_):
                bad.append("%s: ours/%s changed but none of %s moved since the record (rebuild them)" % (mn, rel, ", ".join(any_)))
    pins = {}
    for mn, mf in sorted(mans.items()):
        keys = set()
        for rel in ours:
            if rule(rel):
                a, b = feeds(rel, mf)
                keys.update(a + b)
        pins[mn] = {k: mf[k] for k in sorted(keys) if k in mf}
    return {"note": "(s310 campfix) size + sha256 of every file under ours/ and of the manifest entries they feed, as of the "
                    "last manifest update; checked by test_ours_pins.py (rewrite: test_ours_pins.py --record)",
            "inputs": dict(sorted(ours.items())), "pins": pins}, bad


def self_test():
    """the rules on a made-up tree: s293's exact mistake (camp_text changed, manifests not) must fail, the fix must pass"""
    n = 0
    fails = []

    def ck(name, ok):
        nonlocal n
        n += 1
        print(("ok   " if ok else "FAIL ") + "self: " + name)
        if not ok:
            fails.append(name)

    H = lambda c: c * 64   # noqa: E731
    ours = {"hud/camp_text.txt": {"size": 10, "sha256": H("a")}, "kb/x.wav": {"size": 5, "sha256": H("w")}}
    mf = {"hud/camp_text.txt": {"size": 10, "sha256": H("a")}, "hud/camp_seq.bin": {"size": 99, "sha256": H("s")},
          "sfx/sfx.bin": {"size": 7, "sha256": H("f")}, "hud/hud.bin": {"size": 1, "sha256": H("h")}}
    mans = {"manifest.thispc.json": mf, "manifest.deck.json": copy.deepcopy(mf)}
    rec, bad = record(ours, mans, {})
    ck("a first record of a consistent tree", not bad and not problems(ours, mans, rec))
    ck("pins hold only the fed entries", set(rec["pins"]["manifest.deck.json"]) == {"hud/camp_text.txt", "hud/camp_seq.bin", "sfx/sfx.bin"})
    o2 = copy.deepcopy(ours)
    o2["hud/camp_text.txt"] = {"size": 11, "sha256": H("b")}   # s293: the text changes, both manifests keep the old hashes
    p = problems(o2, mans, rec)
    ck("s293's mistake fails (plain copy in both manifests + changed input)", sum("plain copy" in x for x in p) == 2 and any("changed since" in x for x in p))
    ck("--record refuses it too", bool(record(o2, mans, rec)[1]))
    m2 = copy.deepcopy(mans)
    for m in m2.values():
        m["hud/camp_text.txt"] = dict(o2["hud/camp_text.txt"])   # only the copied text taken in: camp_seq.bin forgotten
    p = problems(o2, m2, rec)
    ck("text taken in, record not rewritten: still fails", any("changed since" in x for x in p) and not any("plain copy" in x for x in p))
    r = record(o2, m2, rec)[1]
    ck("--record refuses while camp_seq.bin keeps its old pin", any("camp_seq.bin" in x for x in r))
    ck("--record --same hud/camp_seq.bin (a comment-only edit) is let through", not record(o2, m2, rec, same=("hud/camp_seq.bin",))[1])
    m2["manifest.deck.json"]["hud/camp_seq.bin"] = {"size": 100, "sha256": H("t")}
    ck("--record refuses while ONE manifest (PC) keeps the old camp_seq.bin", any("manifest.thispc.json" in x and "camp_seq" in x for x in record(o2, m2, rec)[1]))
    m2["manifest.thispc.json"]["hud/camp_seq.bin"] = {"size": 100, "sha256": H("t")}
    rec2, bad = record(o2, m2, rec)
    ck("both manifests rebuilt: --record passes and the check is clean", not bad and not problems(o2, m2, rec2))
    o3 = copy.deepcopy(o2)
    o3["kb/new.bin"] = {"size": 1, "sha256": H("n")}
    ck("a new ours file without a FEEDS rule fails", any("no FEEDS rule" in x for x in problems(o3, m2, rec2)))
    o4 = copy.deepcopy(o2)
    o4["kb/x.wav"] = {"size": 6, "sha256": H("v")}
    ck("a wav changed with sfx.bin unchanged: --record refuses", any("sfx/sfx.bin" in x for x in record(o4, m2, rec2)[1]))
    del o4["kb/x.wav"]
    ck("a removed ours file fails until --record", any("removed" in x for x in problems(o4, m2, rec2)))
    return n, fails


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--record", action="store_true")
    ap.add_argument("--same", action="append", default=[])
    a = ap.parse_args()
    mans = {m: json.load(open(os.path.join(HERE, m), encoding="utf-8"))["files"] for m in MANIFESTS}
    ours = scan_ours()
    rec = json.load(open(RECORD, encoding="utf-8")) if os.path.exists(RECORD) else {}
    if a.record:
        new, bad = record(ours, mans, rec, a.same)
        for b in bad:
            print("REFUSED " + b)
        if bad:
            return 1
        with open(RECORD, "w", encoding="utf-8", newline="\n") as f:
            json.dump(new, f, indent=1, sort_keys=True)
            f.write("\n")
        print("ours_pins.json written: %d ours files, pins %s" % (len(ours), ", ".join("%s %d" % (m, len(p)) for m, p in sorted(new["pins"].items()))))
        return 0
    n, fails = self_test()
    bad = problems(ours, mans, rec)
    for b in bad:
        print("FAIL " + b)
    if not bad:
        print("ok   the tree: %d ours files recorded + plain copies SAME in %s" % (len(ours), " + ".join(MANIFESTS)))
    nf = len(fails) + len(bad)
    print("%d ok, %d FAIL" % (n - len(fails) + (0 if bad else 1), nf))
    return 1 if nf else 0


if __name__ == "__main__":
    sys.exit(main())
