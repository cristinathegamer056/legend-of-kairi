"""Host test of optin.py (s292 melty26): staging an opt-in step's targets + manifest entries into a package's COPY of
tools/sorabuild. Writes only under --tmp; the repo's files are read, never written.

  python -E -B test_optin.py [--tmp D:/SoraBotW/sb/s292/melty26/tmp/optin] [--data <a data folder built WITH nethorse>]
      --data: also run the staged verify.py --expect on it for the nethorse group (every file SAME)
"""
import argparse
import json
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import optin  # noqa: E402

npass = nfail = 0


def check(name, ok, why=""):
    global npass, nfail
    if ok:
        npass += 1
        print("ok   " + name)
    else:
        nfail += 1
        print("FAIL " + name + ("  (%s)" % (why,) if why != "" else ""))


def refused(fn, *a):
    try:
        fn(*a)
    except SystemExit as e:
        return str(e)
    return ""


def copy_tools(dst):
    """the files stage() reads / writes, as mkzip copies them"""
    shutil.rmtree(dst, ignore_errors=True)
    os.makedirs(os.path.join(dst, "nethorse"))
    for rel in ("targets.txt", "manifest.thispc.json", "manifest.deck.json", "verify.py", "sb.py", "nethorse/targets.txt",
                "nethorse/manifest_entries.json"):
        shutil.copy2(os.path.join(HERE, rel), os.path.join(dst, rel))
    return dst


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tmp", default="D:/SoraBotW/sb/s292/melty26/tmp/optin")
    ap.add_argument("--data", default="")
    a = ap.parse_args()
    tmp = os.path.abspath(a.tmp)
    repo_t = open(os.path.join(HERE, "targets.txt"), "rb").read()
    repo_m = open(os.path.join(HERE, "manifest.thispc.json"), "rb").read()
    repo_d = open(os.path.join(HERE, "manifest.deck.json"), "rb").read()

    # the committed entries: exactly the step's targets, and NOT in the repo's default manifests / targets (opt-in stays off)
    ent = optin.load_entries("nethorse")
    nt = optin.read_targets(os.path.join(HERE, "nethorse", "targets.txt"))
    check("entries: one per nethorse target (%d)" % len(nt), set(ent) == {r for r, g in nt} and len(ent) == len(nt) == 67, len(ent))
    base_m, base_d = json.loads(repo_m), json.loads(repo_d)
    check("entries: none in the repo's manifest.thispc.json / manifest.deck.json / targets.txt (the default build is unchanged)",
          not set(ent) & set(base_m["files"]) and not set(ent) & set(base_d["files"]) and
          not set(ent) & {r for r, g in optin.read_targets(os.path.join(HERE, "targets.txt"))})
    check("build id: optin.build_id = the repo manifest's own (verify.py's formula)", optin.build_id(base_m["files"]) == base_m["build_id"])

    # stage on a copy
    st = copy_tools(os.path.join(tmp, "stage1", "sorabuild"))
    was, now = optin.stage(["nethorse"], st, HERE)
    sm = json.load(open(os.path.join(st, "manifest.thispc.json"), encoding="utf-8"))
    check("stage: old id = the repo's, new id = merged()'s", was == base_m["build_id"] and now == optin.merged(base_m, ["nethorse"])["build_id"]
          and sm["build_id"] == now and now != was, (was, now))
    check("stage: the staged manifest = every repo entry + the 67 (s292 mane) (%d files)" % len(sm["files"]),
          len(sm["files"]) == len(base_m["files"]) + 67 and all(sm["files"][k] == v for k, v in base_m["files"].items())
          and all(sm["files"][k] == v for k, v in ent.items()))
    stt = optin.read_targets(os.path.join(st, "targets.txt"))
    check("stage: the staged targets = the repo's + the nethorse lines, in order",
          stt == optin.read_targets(os.path.join(HERE, "targets.txt")) + nt, len(stt))
    check("stage: the Deck manifest in the copy is untouched", open(os.path.join(st, "manifest.deck.json"), "rb").read() == repo_d)
    check("stage: the repo's targets.txt + manifests are untouched",
          open(os.path.join(HERE, "targets.txt"), "rb").read() == repo_t and
          open(os.path.join(HERE, "manifest.thispc.json"), "rb").read() == repo_m and
          open(os.path.join(HERE, "manifest.deck.json"), "rb").read() == repo_d)
    check("stage: the staged files have LF line ends", b"\r\n" not in open(os.path.join(st, "targets.txt"), "rb").read()
          and b"\r\n" not in open(os.path.join(st, "manifest.thispc.json"), "rb").read())
    check("stage: a second stage of the same copy is refused", "staged already" in refused(optin.stage, ["nethorse"], st, HERE))
    check("stage: the repo's own folder is refused", "repo's tools/sorabuild" in refused(optin.stage, ["nethorse"], HERE, HERE))
    check("stage: an unknown key is refused", "unknown key" in refused(optin.stage, ["nope"], copy_tools(os.path.join(tmp, "s2", "sorabuild")), HERE))
    check("stage: no key is refused", "no key" in refused(optin.stage, [], copy_tools(os.path.join(tmp, "s2b", "sorabuild")), HERE))

    # a copy where the step is ON already (its files in the base manifest): refused, nothing written
    st3 = copy_tools(os.path.join(tmp, "s3", "sorabuild"))
    m3 = dict(base_m)
    m3["files"] = dict(base_m["files"], **ent)
    with open(os.path.join(st3, "manifest.thispc.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(m3, f, indent=1, sort_keys=True)
    t3 = open(os.path.join(st3, "targets.txt"), "rb").read()
    msg = refused(optin.stage, ["nethorse"], st3, HERE)
    check("stage: the step ON in the base manifest already -> refused, targets.txt unchanged", "ON there" in msg and
          open(os.path.join(st3, "targets.txt"), "rb").read() == t3 and not os.path.exists(os.path.join(st3, optin.STAGED)), msg)

    # an entries file that does not match the targets: refused
    tools4 = copy_tools(os.path.join(tmp, "s4", "repo"))
    e4 = json.load(open(os.path.join(tools4, "nethorse", "manifest_entries.json"), encoding="utf-8"))
    e4["files"].pop(sorted(e4["files"])[0])
    with open(os.path.join(tools4, "nethorse", "manifest_entries.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(e4, f)
    msg = refused(optin.stage, ["nethorse"], copy_tools(os.path.join(tmp, "s4", "sorabuild")), tools4)
    check("stage: entries missing a target -> refused", "does not list exactly" in msg, msg)

    # (neon s304-6) Linux / Deck manifest staging: manifest.deck.json gets the 67 entries while manifest.thispc.json stays untouched
    st5 = copy_tools(os.path.join(tmp, "s5", "sorabuild"))
    dwas, dnow = optin.stage(["nethorse"], st5, HERE, manifest="manifest.deck.json")
    sd = json.load(open(os.path.join(st5, "manifest.deck.json"), encoding="utf-8"))
    check("stage deck: old id = deck's, new id = merged(deck)'s, thispc untouched",
          dwas == base_d["build_id"] and dnow == optin.merged(base_d, ["nethorse"])["build_id"] and sd["build_id"] == dnow
          and len(sd["files"]) == len(base_d["files"]) + 67
          and open(os.path.join(st5, "manifest.thispc.json"), "rb").read() == repo_m, (dwas, dnow, len(sd["files"])))
    check("stage deck: unknown manifest name refused",
          "unknown manifest" in refused(optin.stage, ["nethorse"], copy_tools(os.path.join(tmp, "s5b", "sorabuild")), HERE, "evil.json"))

    # the staged verify.py --expect on a data folder built WITH the step (the player's check of the 67 files)
    if a.data:
        r = subprocess.run([sys.executable, "-E", "-B", os.path.join(st, "verify.py"), "--out", a.data, "--expect",
                            os.path.join(st, "manifest.thispc.json"), "--group", "nethorse"], capture_output=True, text=True)
        same = r.stdout.count(" SAME")
        check("staged verify --expect --group nethorse on %s: exit 0, 67 SAME" % a.data, r.returncode == 0 and same == 67,
              (r.returncode, same, r.stdout[-300:]))
        r = subprocess.run([sys.executable, "-E", "-B", os.path.join(HERE, "optin.py"), "entries", "nethorse", "--data", a.data, "--check"],
                           capture_output=True, text=True)
        check("optin entries --check on %s: SAME" % a.data, r.returncode == 0 and "SAME" in r.stdout, r.stdout + r.stderr)
    else:
        print("(skipped: the staged verify on real data, no --data)")

    shutil.rmtree(tmp, ignore_errors=True)
    print("%d ok, %d FAIL" % (npass, nfail))
    return 1 if nfail else 0


if __name__ == "__main__":
    sys.exit(main())
