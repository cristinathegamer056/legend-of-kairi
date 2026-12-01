"""Host test for the launchers (s178 M1): run both .bat files under real cmd.exe from install roots / Savage Wind folders whose names hold
cmd specials, with a fake game exe (the text "savagewind.exe" is swapped for "fakegame.exe" in the TEST copy only, so a real running
Savage Wind can neither be started nor blocks the already-running check).

  python tools/installer/test_gameside.py [--keep]     (needs clang on PATH for the fake exe; MSYS2 ucrt64 bin)
"""
import os
import shutil
import stat
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gameside  # noqa: E402

import mkzip  # noqa: E402  (s292 review H1: the release's bin/kairi_env.txt text)

RUNTIME = os.path.normpath(os.path.join(HERE, "..", "..", "runtime"))
# (s292 review H1) the fake exe applies bin/kairi_env.txt beside itself first, the way runtime/main.c kairi_env_init does (the same
# runtime/kairi_env.h: it fills only UNSET variables), so a launcher line that UNSETS a variable the file sets is caught here
C_SRC = r'''#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
#include "kairi_env.h"
static const char *kget(const char *k){return getenv(k);}
static int kput(const char *k,const char *v){return _putenv_s(k,v);}
static void kenv(void){char p[MAX_PATH];DWORD n=GetModuleFileNameA(NULL,p,MAX_PATH);char*s=strrchr(p,'\\');if(!n||n>=MAX_PATH||!s)return;
strcpy(s+1,KAIRI_ENV_FILE);FILE*k=fopen(p,"rb");if(!k)return;static char b[KAIRI_ENV_MAX_FILE+1];size_t m=fread(b,1,KAIRI_ENV_MAX_FILE,k);fclose(k);
KairiEnvCounts kc={0};kairi_env_apply(b,m,kget,kput,&kc);}
int main(int c,char**v){char cwd[1024];kenv();GetCurrentDirectoryA(1024,cwd);
const char*e1=getenv("SAVAGEWIND_SORA_SOLO"),*e2=getenv("SAVAGEWIND_NO_UPDATE_CHECK"),*e3=getenv("SAVAGEWIND_VK_VDYN");
const char*n1=getenv("SAVAGEWIND_SORA_NET"),*n2=getenv("SAVAGEWIND_SORA_NET_KEY"),*n3=getenv("SAVAGEWIND_SORA_NET_PEERS"),*n4=getenv("SAVAGEWIND_SORA_NET_RELEASE");
FILE*f=fopen("fake_marker.txt","w");if(f){fprintf(f,"arg1=%s arg2=%s solo=%s noupd=%s vdyn=%s cwd=%s|net=%s|key=%s|peers=%s|rel=%s\n",c>1?v[1]:"",c>2?v[2]:"",
e1?e1:"-",e2?e2:"-",e3?e3:"-",cwd,n1?n1:"-",n2?n2:"-",n3?n3:"-",n4?n4:"-");fclose(f);}return 0;}
'''
NAMES = ["plain", "with space", "A&B (1)", "x ^ y", "p(a)r", "bang!", "pct 50% done %nosuchvar%", "all & ( ) ! ^ % ' , ; = x", "a&echo pwned&b"]


def build_fake(d):
    src = os.path.join(d, "fake.c")
    with open(src, "w") as f:
        f.write(C_SRC)
    exe = os.path.join(d, "fakegame.exe")
    subprocess.run(["clang", "-O1", "-I", RUNTIME, src, "-o", exe], check=True)
    return exe


def make_data(root, skip=None):
    """the key body files under <root>/data (all but <skip>)"""
    for k in gameside.KEY_FILES:
        if k == skip:
            continue
        p = os.path.join(root, "data", *k.split("/"))
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(b"x")


KEY = "my room.key-1_x 2"       # (s292 mp1b) spaces, dots, dashes, _ (the box's whole character set)


def run_one(base, name, multi, fake, missing=None, manifest_id=None, build_id=None, expect="start", swv=gameside.SW_WANT,
            gid=None, have_gid=None, peers="1.2.3.4:7790", key=KEY, release="0.9.8-alpha", kenv=mkzip.KAIRI_ENV_GITHUB):
    """expect: "start" (the fake exe ran) | "incomplete" | "otherversion" | "swversion" | "gameid" (message shown, exe NOT started).
    (s223) swv: the version line of the Savage Wind folder's sw-manifest.txt (None = no file); gid: data/GAME_ID (None = no file);
    have_gid: <sw>/extracted/swgame.dll.id (LF, as stock writes it; None = no file)"""
    root = os.path.join(base, "root " + name)
    sw = os.path.join(base, "sw " + name)
    os.makedirs(os.path.join(root, "bin"))
    os.makedirs(sw)
    open(os.path.join(sw, "savagewind.ini"), "w").close()
    if swv is not None:
        with open(os.path.join(sw, "sw-manifest.txt"), "wb") as f:
            f.write(b"savagewind-update-manifest 1\nversion " + swv.encode() + b"\nf 00 1 savagewind.exe\n")
    if have_gid is not None:
        os.makedirs(os.path.join(sw, "extracted"))
        with open(os.path.join(sw, "extracted", "swgame.dll.id"), "wb") as f:
            f.write(have_gid.encode() + b"\n")
    shutil.copy2(fake, os.path.join(root, "bin", "fakegame.exe"))
    if kenv is not None:    # (s292 review H1) as mkzip puts it into a release's bin/ (None = no file, as the Deck package / dev)
        with open(os.path.join(root, "bin", "kairi_env.txt"), "wb") as f:   # (mkzip.py: bd/kairi_env.txt, LF)
            f.write(kenv.encode("utf-8"))
    make_data(root, missing)
    if gid is not None:
        with open(os.path.join(root, "data", "GAME_ID"), "wb") as f:
            f.write(gid.encode() + b"\r\n")
    if manifest_id is not None:     # "" = a manifest that has no build id at all
        bl = '  "build_id": "%s",\n' % manifest_id if manifest_id else ""
        with open(os.path.join(root, "manifest.json"), "w") as f:
            f.write('{\n "release": "Legend of Kairi",\n "made": "2026-11-08 14:52:22",\n "data": {\n%s  "files": 143\n }\n}\n' % bl)
    if build_id is not None:
        with open(os.path.join(root, "data", "BUILD_ID"), "wb") as f:
            f.write(build_id.encode() + b"\r\n")
    text = gameside.launcher_text(multi, sw, peers, key, release).replace("savagewind.exe", "fakegame.exe")
    bat = os.path.join(root, "t.bat")
    with open(bat, "wb") as f:
        f.write(text.encode("utf-8"))
    p = subprocess.run('cmd /c ""%s""' % bat, shell=False, capture_output=True, timeout=30, stdin=subprocess.DEVNULL)
    marker = os.path.join(sw, "fake_marker.txt")
    for _ in range(100):
        if os.path.isfile(marker):
            break
        time.sleep(0.1)
    out = p.stdout.decode("mbcs", "replace") + p.stderr.decode("mbcs", "replace")
    if expect != "start":
        want = {"incomplete": ["files are incomplete", "(%s is missing)" % (missing or "").replace("/", "\\"), "Install Legend of Kairi.cmd again"],
                "otherversion": ["files are from another version", "choose Update"],
                "swversion": ["has Savage Wind %s" % (swv or "an unknown version"), "made for Savage Wind %s" % gameside.SW_WANT],
                "gameid": ["game code in your Savage Wind folder is not the one", "Install Legend of Kairi.cmd again"],
                "nopeers": ["still needs your friends' addresses", "Invite friends"],     # (s292 mp1b)
                "nokey": ["still needs a room key", "Invite friends"]}[expect]
        return (not os.path.isfile(marker)) and p.returncode == 1 and all(w in out for w in want), out
    m = open(marker).read() if os.path.isfile(marker) else ""
    ok = "arg1=extracted arg2=--no-launch-flags " in m and os.path.normcase(sw) in os.path.normcase(m)
    # (s223) Solo: SOLO=1. (s292 review H1) Multiplayer: SOLO=0 AFTER bin/kairi_env.txt (SOLO=1 there fills an unset one; 0 = not
    # solo in runtime/sora_net.h net_solo, atoi != 0)
    ok = ok and "noupd=1 vdyn=0" in m and (("solo=1 " in m) if not multi else ("solo=0 " in m))
    out += "\n--- fake marker ---\n" + m
    # (s292 mp1b) Multiplayer: net on, the room key exactly as typed, the peers, the release; Solo: net off, no peers, no key
    if multi:
        ok = ok and "|net=1|key=%s|peers=%s|rel=%s" % (key, peers, release or "-") in m
    else:
        ok = ok and "|net=0|key=-|peers=-|rel=-" in m
    return ok and "incomplete" not in out and "another version" not in out, out


def test_peers():
    """(S3) the friend's PEERS survives a rerun however the line was edited; the .bat is replaced via a temp file"""
    d = tempfile.mkdtemp(prefix="loktest_", dir=os.environ.get("LOK_TEST_TMP"))
    try:
        sw = os.path.join(d, "sw")
        os.makedirs(sw)
        cases = [('set "PEERS=100.1.2.3:7790"', "100.1.2.3:7790"), ("set PEERS=100.1.2.3:7790", "100.1.2.3:7790"),
                 ("  SET   PEERS = 100.1.2.3:7790  ", "100.1.2.3:7790"), ("set PEERS=100.1.2.3:7790 & rem bob", "100.1.2.3:7790"),
                 ('set "PEERS=1.1.1.1:7790,2.2.2.2:7790"', "1.1.1.1:7790,2.2.2.2:7790"), ('set "PEERS="', gameside.PLACEHOLDER)]
        for line, want in cases:
            p = os.path.join(d, "m.bat")
            t = gameside.launcher_text(True, sw, "OLD:1").replace('set "PEERS=OLD:1"', line)
            assert line in t
            with open(p, "wb") as f:
                f.write(t.encode())
            got = gameside._kept_peers(p)
            assert got == want, (line, got)
            gameside._write_bat(p, gameside.launcher_text(True, sw, got))
            assert gameside._kept_peers(p) == want and not os.path.exists(p + ".tmp")
        assert gameside._kept_peers(os.path.join(d, "nofile.bat")) == gameside.PLACEHOLDER
        print("OK   peers kept (%d forms)" % len(cases))
    finally:
        shutil.rmtree(d, ignore_errors=True)


def run_bugreport(base, name, short=False):
    """(s183) 'Make bug report.bat' under real cmd.exe from an install root / Savage Wind folder whose names hold cmd specials:
    one zip with the logs, install logs, manifest, launchers, savagewind.ini, data_listing and a systeminfo.txt; no saves, no game files."""
    import zipfile
    root = os.path.join(base, "root " + name)
    sw = os.path.join(base, "sw " + name)
    dest = os.path.join(base, "dest")
    for d in (os.path.join(root, "logs"), os.path.join(root, "work", "logs"), os.path.join(root, "data"), os.path.join(sw, "save", "save_0"),
              os.path.join(sw, "extracted"), dest):
        os.makedirs(d)
    files = {os.path.join(root, "logs", "last.log"): "LAST LOG", os.path.join(root, "logs", "prev.log"): "PREV LOG",
             os.path.join(root, "work", "logs", "install.log"): "INSTALL LOG", os.path.join(root, "manifest.json"): '{"version": "9"}',
             os.path.join(sw, "savagewind.ini"): "[x]\nfoo=1\n", os.path.join(sw, "save", "save_0", "caption.sav"): "SAVE",
             os.path.join(sw, "extracted", "game.bin"): "GAMEFILE", os.path.join(root, "data", "sora_model.bin"): "DATA"}
    for p, t in files.items():
        with open(p, "w") as f:
            f.write(t)
    with open(os.path.join(root, gameside.SOLO), "wb") as f:
        f.write(gameside.launcher_text(False, sw).encode("utf-8"))
    bat = os.path.join(root, gameside.BUGREPORT)
    gameside._write_bat(bat, gameside.bugreport_text(sw))
    gameside._write_bat(os.path.join(root, gameside.BUGREPORT_PS1), gameside.bugreport_ps_text())
    mt = gameside.launcher_text(True, sw, "100.64.1.2:7790,100.64.3.4:7790", "sekrit room words")
    # (s292 review L3) hand edits: an old key commented out, a key typed straight onto the NET_KEY line, a quote inside the value
    hand = ['rem set "ROOMKEY=old-key-1234"', 'set ROOMKEY=my "hidden" words', 'set "SAVAGEWIND_SORA_NET_KEY=typed-key-5678"']
    assert mt.count('set "ROOMKEY=sekrit room words"\r\n') == 1
    mt = mt.replace('set "ROOMKEY=sekrit room words"\r\n', 'set "ROOMKEY=sekrit room words"\r\n' + "".join(h + "\r\n" for h in hand))
    gameside._write_bat(os.path.join(root, gameside.MULTI), mt)
    if short:  # run it through the 8.3 short path (%~dp0 is then short): data_listing must still cut the right names
        q = subprocess.run('cmd /c for %I in ("' + bat + '") do @echo %~sI', capture_output=True, timeout=30, stdin=subprocess.DEVNULL)
        sb = q.stdout.decode("mbcs", "replace").strip()
        if not sb or "~" not in sb or not os.path.isfile(sb):
            return True, "no 8.3 short names on this volume: skipped"
        bat = sb
    env = dict(os.environ, KAIRI_BUGREPORT_DIR=dest)
    p = subprocess.run('cmd /c ""%s""' % bat, shell=False, capture_output=True, timeout=180, stdin=subprocess.DEVNULL, env=env)
    out = p.stdout.decode("mbcs", "replace") + p.stderr.decode("mbcs", "replace")
    zs = [f for f in os.listdir(dest) if f.startswith("Legend of Kairi bug report ") and f.endswith(".zip")]
    if len(zs) != 1:
        return False, "no single zip in dest: %s\n%s" % (zs, out)
    z = zipfile.ZipFile(os.path.join(dest, zs[0]))
    names = [n.replace("\\", "/") for n in z.namelist()]
    blob = {n.replace("\\", "/"): z.read(n) for n in z.namelist() if not n.endswith("/")}
    need = ["logs/last.log", "logs/prev.log", "work_logs/install.log", "install_folder/manifest.json", "launchers/" + gameside.SOLO,
            "launchers/" + gameside.BUGREPORT, "savagewind_folder/savagewind.ini", "systeminfo.txt", "data_listing.txt",
            "vulkaninfo.txt"]  # (s235) the driver's own report (or the "not found" / "failed" line)
    missing = [n for n in need if n not in names]
    bad = [n for n in names if "caption.sav" in n or "game.bin" in n or "save_0" in n]
    si = blob.get("systeminfo.txt", b"").decode("utf-8", "replace")
    ok = not missing and not bad and "GPU:" in si and "RAM:" in si and "Windows:" in si and blob.get("logs/last.log", b"").strip() == b"LAST LOG"
    ok = ok and "sora_model.bin" in blob.get("data_listing.txt", b"").decode("utf-8", "replace") and "Done." in out
    # the data listing names are relative to the install root ("data\\sora_model.bin"), also from a short path
    ok = ok and any(l.startswith("data\\sora_model.bin") for l in blob.get("data_listing.txt", b"").decode("utf-8-sig", "replace").splitlines())
    # the zip's copy of the multiplayer launcher has no IPs; the real one in the install root keeps them
    mp = blob.get("launchers/" + gameside.MULTI, b"").decode("utf-8", "replace")
    ok = ok and "<removed>" in mp and "100.64" not in mp.replace("100.101.102.103", "")
    ok = ok and "100.64.1.2" in open(os.path.join(root, gameside.MULTI), encoding="utf-8").read()
    # (s292 mp1b) the room key too: blanked in the zip copy, kept in the real launcher
    ok = ok and 'set "ROOMKEY=<removed>' in mp and "sekrit" not in mp and "sekrit room words" in open(os.path.join(root, gameside.MULTI), encoding="utf-8").read()
    # (s292 review L3) the hand edits are blanked too; the launcher's own %variable% lines and the Solo launcher's empty ones stay
    ok = ok and not any(w in mp for w in ("old-key-1234", "hidden", "typed-key-5678")) and "rem set \"ROOMKEY=<removed>" in mp
    ok = ok and 'set "SAVAGEWIND_SORA_NET_KEY=%ROOMKEY%"' in mp and 'set "SAVAGEWIND_SORA_NET_PEERS=%PEERS%"' in mp
    so = blob.get("launchers/" + gameside.SOLO, b"").decode("utf-8", "replace")
    ok = ok and 'set "SAVAGEWIND_SORA_NET_PEERS="' in so and "<removed>" not in so
    ok = ok and "launchers/" + gameside.BUGREPORT_PS1 in names
    return ok, "missing=%s bad=%s\n%s\n--- systeminfo ---\n%s" % (missing, bad, out, si)


def test_bugreport_text():
    """(s183) the .bat is CRLF, ascii for an ascii path, utf-8 + chcp for another, % doubled, the script marker is a PowerShell comment"""
    t = gameside.bugreport_text(r"C:\Games\a%b&c\Savage Wind")
    assert "\r\n" in t and "\n" not in t.replace("\r\n", ""), "CRLF"
    assert r'set "GAME=C:\Games\a%%b&c\Savage Wind"' in t, [l for l in t.split("\r\n") if "GAME" in l]
    assert "chcp" not in t and "Invoke-Expression" not in t and "-Command" not in t and "ReadAllText" not in t
    assert '-File "%~dp0make_bug_report.ps1"' in t and "exit /b 0" in t and "pause" in t
    ps = gameside.bugreport_ps_text()
    assert ps.isascii() and "\r\n" in ps and "Invoke-Expression" not in ps and "$env:SORA_ROOT" in ps and "<removed>" in ps
    u = gameside.bugreport_text("C:\\Spiele\\M\u00fcnchen")
    assert "System32" in u and "chcp.com" in u and " 65001 " in u
    print("OK   bug report text")


def test_scrub():
    """(s185 sec) the bug report holds no IPs, Windows user names, PC name or player names; versions / timestamps / loopback stay; a file that
    is not plain text is left out (scrub_notes.txt says so)"""
    import zipfile
    base = tempfile.mkdtemp(prefix="loktest_", dir=os.environ.get("LOK_TEST_TMP"))
    try:
        root, sw, dest = (os.path.join(base, n) for n in ("root", "sw", "dest"))
        for d in (os.path.join(root, "logs"), os.path.join(root, "work", "logs"), sw, dest):
            os.makedirs(d, exist_ok=True)
        log = ("12:34:56 Legend of Kairi 0.4.1 build 1.9.0 data 10.0.26200.1.5\n"
               "[net] peer pinned to 100.64.12.200:7790\n[net] peer 2 joined: Zorbax Friend 100.101.102.103:7790\n"
               "[net] peer 3 joined: Bob\nlocal 127.0.0.1:7790 any 0.0.0.0 bad 999.1.2.3\n"
               "[net] peer pinned to \"my-deck.tail9999.ts.net\" -> 100.64.12.200:7790 and host-2.tail1a2b.ts.net.:7795\n"
               "SAVAGEWIND_SORA_NET_NAME=Alice Realname\n"
               "v6 fd7a:115c:a1e0::1234:5678 and 2001:db8:0:0:0:0:0:1 and fe80::1%12 ts 2026-11-09 01:02:03:456 Foo::bar\n"
               "path C:\\Users\\Zorbax\\AppData\\Local\\x and C:/Users/Other Person/y and D:\\Users\\Jane Doe\\z; host ZORBOX-PC ok; ab zorbax. zorbaxx\n")
        mp_bat = gameside.launcher_text(True, sw, "my-deck.tail9999.ts.net:7790", "sekrit room words", "0.3.0-alpha", name="Alice Realname")
        mp_bat += 'rem set "SAVAGEWIND_SORA_NET_NAME=Hand Typed Name"\r\n'
        texts = {os.path.join(root, "logs", "last.log"): log,
                 os.path.join(root, "work", "logs", "install.log"): "C:\\Users\\Zorbax\\kit\n",
                 os.path.join(root, "manifest.json"): '{"version": "0.4.1"}', os.path.join(sw, "savagewind.ini"): "[x]\n",
                 os.path.join(root, gameside.MULTI): mp_bat}
        for p, t in texts.items():
            with open(p, "w", newline="") as f:
                f.write(t)
        with open(os.path.join(root, "logs", "bin.log"), "wb") as f:      # UTF-16 (BOM + NULs): not plain text, left out
            f.write("peer 100.1.2.3 Zorbax\r\n".encode("utf-16"))
        with open(os.path.join(root, "logs", "prev.log"), "wb") as f:     # (s185 review) stray NULs (a crash mid-write): kept, scrubbed
            f.write(b"12:34:56 crash at 0x00007FF6A1B2C3D4 peer 100.9.8.7:7790 C:\\Users\\Zorbax\\x\n" + b"\x00" * 512 + b"tail line\n")
        ps1 = os.path.join(root, gameside.BUGREPORT_PS1)
        gameside._write_bat(ps1, gameside.bugreport_ps_text())
        env = dict(os.environ, KAIRI_BUGREPORT_DIR=dest, SORA_ROOT=root + "\\", GAME=sw, USERNAME="Zorbax", COMPUTERNAME="ZORBOX-PC")
        pse = os.path.join(os.environ.get("SystemRoot", r"C:\Windows"), "System32", "WindowsPowerShell", "v1.0", "powershell.exe")
        p = subprocess.run([pse, "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", ps1],
                           capture_output=True, timeout=180, stdin=subprocess.DEVNULL, env=env)
        out = p.stdout.decode("mbcs", "replace") + p.stderr.decode("mbcs", "replace")
        zs = [f for f in os.listdir(dest) if f.endswith(".zip")]
        assert len(zs) == 1, out
        z = zipfile.ZipFile(os.path.join(dest, zs[0]))
        blob = {n.replace("\\", "/"): z.read(n).decode("utf-8", "replace") for n in z.namelist() if not n.endswith("/")}
        allt = "\n".join(blob.values()).lower()
        for bad in ("100.64.12.200", "100.101.102.103", "zorbax ", "zorbax\\", "zorbax.", "zorbox", "other person", "jane",
                    "fd7a:115c", "2001:db8", "fe80::1", "zorbax friend", "joined: bob",
                    "alice realname", "hand typed name", "my-deck.tail9999.ts.net", "host-2.tail1a2b.ts.net", "sekrit room"):
            assert bad not in allt, (bad, blob)
        lg = blob["logs/last.log"]
        for keep in ("0.4.1", "build 1.9.0", "10.0.26200.1.5", "12:34:56", "127.0.0.1", "0.0.0.0", "999.1.2.3", "2026-11-09 01:02:03:456", "Foo::bar", "zorbaxx"):
            assert keep in lg, (keep, lg)
        assert "peer pinned to <ip>:7790" in lg and "joined: <player> <ip>:7790" in lg and "joined: <player>\n" in lg, lg
        assert 'peer pinned to "<tailscale>" -> <ip>:7790 and <tailscale>:7795' in lg, lg
        assert "SAVAGEWIND_SORA_NET_NAME=<removed>" in lg, lg
        mp = blob["launchers/" + gameside.MULTI]
        assert 'set "PLAYERNAME=<removed>' in mp and 'set "SAVAGEWIND_SORA_NET_NAME=%PLAYERNAME%"' in mp and 'set "SAVAGEWIND_SORA_NET_NAME=%USERNAME%"' in mp, mp
        assert 'rem set "SAVAGEWIND_SORA_NET_NAME=<removed>' in mp, mp
        assert "\\Users\\<user>\\AppData" in lg and "/Users/<user>/y" in lg and "host <pc> ok" in lg and "ab <user>." in lg, lg
        assert "logs/bin.log" not in blob and "bin.log" in blob.get("scrub_notes.txt", ""), list(blob)
        pv = blob.get("logs/prev.log", "")
        assert pv == "12:34:56 crash at 0x00007FF6A1B2C3D4 peer <ip>:7790 C:\\Users\\<user>\\x\ntail line\n", repr(pv)
        assert "NUL bytes removed: logs\\prev.log" in blob["scrub_notes.txt"], blob["scrub_notes.txt"]
        assert "0.4.1" in blob["install_folder/manifest.json"]
        assert "Users\\<user>\\kit" in blob["work_logs/install.log"]
        print("OK   bug report scrub")
    finally:
        shutil.rmtree(base, ignore_errors=True)


def test_bugreport_hang():
    """(s293 bugzip) vulkaninfo hangs and a child it started keeps its output pipes open (the fake: a .cmd whose ping goes on after the
    .cmd is stopped), a log is locked by another program, and one file in the report folder stays locked: the zip is still made, in
    bounded time, with what vulkaninfo wrote before it was stopped, the --summary second try (implicit layers off) and notes saying so"""
    import zipfile, msvcrt, time
    base = tempfile.mkdtemp(prefix="loktest_", dir=os.environ.get("LOK_TEST_TMP"))
    lockf = None
    pse = os.path.join(os.environ.get("SystemRoot", r"C:\Windows"), "System32", "WindowsPowerShell", "v1.0", "powershell.exe")
    try:
        root, sw, dest, fk = (os.path.join(base, n) for n in ("root", "sw", "dest", "fake vk"))
        for d in (os.path.join(root, "logs"), os.path.join(root, "work", "logs"), sw, dest, fk):
            os.makedirs(d, exist_ok=True)
        with open(os.path.join(root, "logs", "last.log"), "w") as f:
            f.write("LAST LOG\n")
        with open(os.path.join(root, "logs", "locked.log"), "w") as f:
            f.write("LOCKED LOG " * 100)
        fake = os.path.join(fk, "vulkaninfo.cmd")
        with open(fake, "w", newline="\r\n") as f:
            f.write("@echo off\n"
                    "echo layers_disable=[%VK_LOADER_LAYERS_DISABLE%]\n"
                    'if "%~1"=="--summary" (\n'
                    "  echo SUMMARY OK\n"
                    "  exit /b 0\n"
                    ")\n"
                    "echo VK FULL START\n"
                    "echo VK STDERR LINE 1>&2\n"
                    "ping -n 47 127.0.0.1\n"
                    "echo NEVER HERE\n")
        ps1 = os.path.join(root, gameside.BUGREPORT_PS1)
        gameside._write_bat(ps1, gameside.bugreport_ps_text())
        lockf = open(os.path.join(root, "logs", "locked.log"), "rb")
        msvcrt.locking(lockf.fileno(), msvcrt.LK_NBRLCK, 1100)        # another program holds a byte-range lock on this log
        env = dict(os.environ, KAIRI_BUGREPORT_DIR=dest, SORA_ROOT=root + "\\", GAME=sw, KAIRI_BUGREPORT_VULKANINFO=fake,
                   KAIRI_BUGREPORT_VK_MS="3000", KAIRI_BUGREPORT_TEST_LOCK="held_open.txt")
        # output into a FILE, not a pipe: the fake's ping inherits PowerShell's own handles, and a pipe would keep THIS test waiting for
        # the ping (on a player's PC the console is no pipe). The ping lasts ~46 s: the script must not wait for it.
        ofn = os.path.join(base, "ps_out.txt")
        t0 = time.time()
        with open(ofn, "wb") as of:
            p = subprocess.run([pse, "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", ps1],
                               stdout=of, stderr=subprocess.STDOUT, timeout=40, stdin=subprocess.DEVNULL, env=env)
        dt = time.time() - t0
        with open(ofn, "rb") as of:
            out = of.read().decode("mbcs", "replace")
        zs = [f for f in os.listdir(dest) if f.endswith(".zip")]
        assert p.returncode == 0 and len(zs) == 1 and "Done." in out, out
        z = zipfile.ZipFile(os.path.join(dest, zs[0]))
        names = z.namelist()
        assert all("\\" not in n for n in names), names
        blob = {n: z.read(n).decode("utf-8", "replace") for n in names}
        vt, vn = blob.get("vulkaninfo.txt", ""), blob.get("vulkaninfo_notes.txt", "")
        assert "VK FULL START" in vt and "layers_disable=[]" in vt and "NEVER HERE" not in vt, (vt, names)
        assert "VK STDERR LINE" in blob.get("vulkaninfo_err.txt", ""), names
        vs = blob.get("vulkaninfo_summary.txt", "")
        assert "SUMMARY OK" in vs and "layers_disable=[~implicit~]" in vs, (vs, out)
        assert "try 1" in vn and "did not finish in 3 s: stopped" in vn and "pipes were still open" in vn, vn
        assert "try 2, vulkaninfo --summary (VK_LOADER_LAYERS_DISABLE=~implicit~): finished in" in vn and "exit code 0" in vn, vn
        assert "cut off at the end" in vn, vn
        sn = blob.get("scrub_notes.txt", "")
        assert "held_open.txt" not in names and "could not be read or scrubbed" in sn and "held_open.txt" in sn, (sn, names)
        assert "could not be removed from the report folder either" in sn, sn
        assert blob.get("logs/last.log", "").strip() == "LAST LOG", names
        si = blob.get("systeminfo.txt", "")
        assert "could not copy" in si and "locked.log" in si, si
        assert dt < 30, dt
        print("OK   bug report: hung vulkaninfo + its child holding the pipes, a locked log, a locked report file: zip made in %.1f s" % dt)
    finally:
        if lockf:
            try:
                lockf.seek(0)
                msvcrt.locking(lockf.fileno(), msvcrt.LK_UNLCK, 1100)
            except OSError:
                pass
            lockf.close()
        # the fake's ping (it would end on its own in ~46 s): found by its own command line, stopped by PID
        q = subprocess.run([pse, "-NoProfile", "-Command",
                            "Get-CimInstance Win32_Process -Filter \"Name='PING.EXE'\" | Where-Object { $_.CommandLine -like '*-n 47 127.0.0.1*' } | "
                            "ForEach-Object { $_.ProcessId }"], capture_output=True, timeout=60, stdin=subprocess.DEVNULL)
        for pid in q.stdout.decode("ascii", "replace").split():
            if pid.isdigit():
                subprocess.run([os.path.join(os.environ.get("SystemRoot", r"C:\Windows"), "System32", "taskkill.exe"), "/PID", pid, "/F"],
                               capture_output=True, timeout=30)
        time.sleep(1)
        shutil.rmtree(base, ignore_errors=True)


def test_no_bare_tools():
    """(s185 sec) the generated .bat files start cmd / powershell / chcp / tasklist by full System32 path only"""
    import re as _re
    sw = r"C:\Games\Savage Wind"
    pat = _re.compile(r"(?i)(^|[\s\"=(])(cmd|powershell|chcp|tasklist|findstr|systeminfo|ipconfig|where|timeout|reg|icacls|robocopy|tar)(\.exe|\.com)?(\s|$|\")")
    for t in (gameside.launcher_text(False, sw), gameside.launcher_text(True, sw), gameside.bugreport_text(sw), gameside.bugreport_text("C:\\M\u00fcnchen")):
        for l in t.split("\r\n"):
            if l.lstrip().lower().startswith(("rem ", "echo ")):
                continue
            assert not pat.search(l), l
    assert '/min "%SystemRoot%\\System32\\cmd.exe" /c' in gameside.launcher_text(False, sw)
    for f in os.listdir(os.path.join(HERE, "templates")):
        t = open(os.path.join(HERE, "templates", f), encoding="utf-8").read()
        assert not _re.search(r"(?im)^\s*(cmd|powershell|chcp|tasklist|findstr|timeout)\b", t), f
    print("OK   no bare tool names in the launchers")


def test_friends():
    """(s292 mp1b) the Invite friends box: parse / check / make a key; the launcher keeps both values across a re-install and an
    update; the box's Save edits only the two lines; the precedence of a hand edit, the box and 0.1.4's kept copy"""
    P = gameside.parse_friends
    assert P("") == ([], []) and P(" \n\n ") == ([], [])
    assert P("100.101.102.103") == (["100.101.102.103:7790"], [])
    assert P("100.1.2.3:7791\n 100.4.5.6 , 100.4.5.6;100.1.2.3:7791") == (["100.1.2.3:7791", "100.4.5.6:7790"], [])
    assert P("100.001.002.003") == (["100.1.2.3:7790"], [])
    assert P("my-pc\nmy-pc.tailnet.ts.net:7791") == (["my-pc:7790", "my-pc.tailnet.ts.net:7791"], [])
    for bad, word in (("not_valid!", "not a Tailscale name"), ("-my-pc", "not a Tailscale name"), ("fd7a:115c::1", "IPv6"),
                      ("1.2.3", "not a Tailscale name"), ("1.2.3.256", "0 to 255"), ("1.2.3.4:0", "port"), ("1.2.3.4:70000", "port"),
                      ("127.0.0.1", "this PC itself"), ("0.1.2.3", "not a friend"), ("239.1.1.1", "not a friend"),
                      ("1.2.3.4:", "port"), ("1.2.3.4:x", "port")):
        got, errs = P(bad)
        assert got == [] and len(errs) == 1 and word in errs[0], (bad, errs)
    got, errs = P("1.1.1.1 2.2.2.2 3.3.3.3 4.4.4.4")
    assert len(got) == 4 and len(errs) == 1 and "At most 3" in errs[0], errs
    got, errs = P("100.88.12.34 100.9.9.9", mine=["100.88.12.34"])
    assert got == ["100.9.9.9:7790"] and len(errs) == 1 and "own address" in errs[0], errs
    C = gameside.check_key
    assert C("  my room key 1 ") == ("my room key 1", "")  # (s293 mpsec5: 12+ characters)
    assert C("")[1] and C("short")[1] and C("x" * 65)[1] and C('bad"quote')[1] and C("pct%key%x")[1] and C("amp&key&x")[1]
    assert C("x" * 64) == ("x" * 64, "") and C("abcdefghijkl") == ("abcdefghijkl", "") and C("abcdefghijk")[1] and C("abcdefgh")[1]
    ks = {gameside.make_room_key() for _ in range(50)}
    assert len(ks) == 50 and all(C(k) == (k, "") and k.startswith("kairi-") and len(k) == 20 for k in ks), ks
    assert not any(ch in k[6:] for k in ks for ch in "ilo01"), ks
    d = tempfile.mkdtemp(prefix="loktest_", dir=os.environ.get("LOK_TEST_TMP"))
    try:
        sw = os.path.join(d, "sw")
        os.makedirs(sw)
        bat = os.path.join(d, gameside.MULTI)
        # nothing anywhere: placeholder + no key; the box's saved values fill in
        assert gameside.multi_values(d) == (gameside.PLACEHOLDER, "")
        assert gameside.multi_values(d, {"peers": "100.1.1.1:7790", "key": "box key 1111"}) == ("100.1.1.1:7790", "box key 1111")
        # 0.1.4's launcher kept as text in work/removed (s223): its PEERS comes back
        os.makedirs(os.path.join(d, *gameside.REMOVED_DIR))
        with open(os.path.join(d, *gameside.REMOVED_DIR, gameside.MULTI + ".txt"), "w") as f:
            f.write('@echo off\r\nset "PEERS=100.64.7.7:7790"\r\n')
        assert gameside.multi_values(d) == ("100.64.7.7:7790", "")
        # a launcher with values (a hand edit counts) wins over the box's old saved values, unless the box was saved this run
        gameside._write_bat(bat, gameside.launcher_text(True, sw, "100.2.2.2:7790", "hand key 2222", "0.2.4-alpha"))
        assert gameside.multi_values(d, {"peers": "100.1.1.1:7790", "key": "box key 1111"}) == ("100.2.2.2:7790", "hand key 2222")
        assert gameside.multi_values(d, {"peers": "100.1.1.1:7790", "key": "box key 1111", "now": True}) == ("100.1.1.1:7790", "box key 1111")
        assert gameside.multi_values(d, {"peers": "", "key": "", "now": True}) == (gameside.PLACEHOLDER, "")
        # the box's Save on an installed launcher: only the two lines change
        before = open(bat, "rb").read()
        assert gameside.set_multi_values(bat, "100.3.3.3:7790,100.4.4.4:7791", "new key 33333")
        after = open(bat, "rb").read()
        assert gameside._kept_peers(bat) == "100.3.3.3:7790,100.4.4.4:7791" and gameside._kept_key(bat) == "new key 33333"
        bl, al = before.split(b"\r\n"), after.split(b"\r\n")
        assert len(bl) == len(al) and [i for i in range(len(bl)) if bl[i] != al[i]] == [
            i for i, l in enumerate(bl) if l.startswith((b'set "PEERS=', b'set "ROOMKEY='))], "only the two lines"
        assert b"\n" not in after.replace(b"\r\n", b"") and not os.path.exists(bat + ".tmp")
        assert gameside.set_multi_values(bat, "", "") and gameside._kept_peers(bat) == gameside.PLACEHOLDER and gameside._kept_key(bat) == ""
        with open(os.path.join(d, "old.bat"), "w") as f:        # 0.1.4's launcher has no ROOMKEY line: not edited
            f.write('@echo off\r\nset "PEERS=100.64.7.7:7790"\r\n')
        assert not gameside.set_multi_values(os.path.join(d, "old.bat"), "100.9.9.9:7790", "k" * 8)
        assert "100.64.7.7" in open(os.path.join(d, "old.bat")).read()
        assert not gameside.set_multi_values(os.path.join(d, "nofile.bat"), "100.9.9.9:7790", "k" * 8)
        # kept across install_game_side (a re-install and an update rewrite the launchers): fake release with bin/ + manifest
        rel = os.path.join(d, "rel & co")
        os.makedirs(os.path.join(rel, "bin"))
        for n in gameside.NEEDED:
            with open(os.path.join(rel, "bin", n), "wb") as f:
                f.write(b"x")
        with open(os.path.join(rel, "manifest.json"), "w") as f:
            f.write('{"release": "Legend of Kairi", "version": "0.2.4-alpha", "multiplayer": true}')   # (s293 twopkg: the multiplayer download)
        logs = []
        r = gameside.install_game_side(rel, sw, logs.append, release=rel, friends={"peers": "100.5.5.5:7790", "key": "first key 111"})
        mb = r["multi"]
        assert os.path.isfile(mb) and gameside._kept_peers(mb) == "100.5.5.5:7790" and gameside._kept_key(mb) == "first key 111", logs
        txt = open(mb, encoding="utf-8").read()
        assert 'set "SAVAGEWIND_SORA_NET_RELEASE=0.2.4-alpha"' in txt and 'set "SAVAGEWIND_SORA_NET_KEY=%ROOMKEY%"' in txt
        # (s292 review H1) SOLO=0 (an unset one is filled with 1 by bin/kairi_env.txt), never SOLO=1 / empty
        assert "SAVAGEWIND_SORA_SOLO=1" not in txt and 'SAVAGEWIND_SORA_SOLO="' not in txt and "\nset SAVAGEWIND_SORA_SOLO=0\n" in txt
        assert "set SAVAGEWIND_SORA_NET=1" in txt
        assert r["friends"] == 1 and r["key_set"] and not any("first key" in l or "100.5.5.5" in l for l in logs), logs
        assert any("1 friend address(es), room key set" in l for l in logs), logs
        solo = open(r["solo"], encoding="utf-8").read()
        assert "ROOMKEY" not in solo and "NET_KEY" not in solo and "SAVAGEWIND_SORA_SOLO=1" in solo
        gameside.set_multi_values(mb, "100.6.6.6:7790", "edited key 6")       # the box later / a hand edit
        r = gameside.install_game_side(rel, sw, logs.append, release=rel, friends={"peers": "100.5.5.5:7790", "key": "first key 111"})
        assert gameside._kept_peers(mb) == "100.6.6.6:7790" and gameside._kept_key(mb) == "edited key 6", "kept across a re-install"
        r = gameside.install_game_side(rel, sw, logs.append, release=rel)      # an update (Update.bat: no box values at all)
        assert gameside._kept_peers(mb) == "100.6.6.6:7790" and gameside._kept_key(mb) == "edited key 6", "kept across an update"
        # (s292 review M1) a hand-typed key with & in the quoted form survives a re-install whole (one log line, never the key);
        # the unquoted form stops at & as cmd itself does
        t = open(mb, "rb").read().decode("utf-8").replace('set "ROOMKEY=edited key 6"', 'set "ROOMKEY=tom & jerry 1999"')
        with open(mb, "wb") as f:
            f.write(t.encode("utf-8"))
        assert gameside._kept_key(mb) == "tom & jerry 1999"
        logs.clear()
        r = gameside.install_game_side(rel, sw, logs.append, release=rel)
        assert gameside._kept_key(mb) == "tom & jerry 1999" and 'set "ROOMKEY=tom & jerry 1999"\r\n' in open(mb, "rb").read().decode()
        assert any("unusual characters" in l for l in logs) and not any("jerry" in l for l in logs), logs
        for line, want in (('set ROOMKEY=tom & jerry', "tom"), ('  SET  "ROOMKEY = a&b (c) ^d 1"  ', "a&b (c) ^d 1"),
                           ('set "ROOMKEY=no closing quote & x', "no closing quote & x"), ('set "ROOMKEY="', "")):
            with open(mb, "wb") as f:
                f.write(t.replace('set "ROOMKEY=tom & jerry 1999"', line).encode("utf-8"))
            assert gameside._kept_key(mb) == want, (line, gameside._kept_key(mb))
        # (s292 review L4) a launcher that cannot be written: False, no .tmp left (it would hold the key), the file unchanged
        gameside._write_bat(mb, t)
        before = open(mb, "rb").read()
        os.chmod(mb, stat.S_IREAD)
        try:
            assert gameside.set_multi_values(mb, "100.8.8.8:7790", "new key 88888") is False
            assert not os.path.exists(mb + ".tmp") and open(mb, "rb").read() == before
        finally:
            os.chmod(mb, stat.S_IREAD | stat.S_IWRITE)
        # (s292 review L2) unchecked box values never reach the launcher: multi_values drops what parse_friends / check_key refuse
        fresh = os.path.join(d, "fresh")
        os.makedirs(fresh)
        bad = {"peers": '1.2.3.4:7790"\r\ncalc.exe & rem ', "key": 'k"\r\nstart calc.exe\r\nrem '}
        assert gameside.multi_values(fresh, bad) == (gameside.PLACEHOLDER, "")
        assert gameside.clean_saved("100.1.1.1, 100.2.2.2:7791", " a good key 1 ") == ("100.1.1.1:7790,100.2.2.2:7791", "a good key 1")
        assert gameside.clean_saved(["x"], 5) == ("", "") and gameside.clean_saved("1.1.1.1 2.2.2.2 3.3.3.3 4.4.4.4", "short") == ("", "")
        print("OK   Invite friends: parse / check / make key, launcher values kept (re-install, update), Save edits two lines, "
              "quoted & key kept, read-only launcher, unchecked values dropped")
    finally:
        shutil.rmtree(d, ignore_errors=True)


def main():
    test_friends()
    test_peers()
    test_bugreport_text()
    test_no_bare_tools()
    test_scrub()
    test_bugreport_hang()
    if "--quick" in sys.argv:      # (s293) the text / scrub / hang tests only, not the launcher + real bug report runs
        return 0
    base =tempfile.mkdtemp(prefix="loktest_", dir=os.environ.get("LOK_TEST_TMP"))
    fail = 0
    try:
        fake = build_fake(base)
        for name in NAMES:
            for multi in (False, True):
                ok, out = run_one(os.path.join(base, "n%d%d" % (NAMES.index(name), multi)), name, multi, fake)
                print("%-4s %-30s %s" % ("OK" if ok else "FAIL", name, "multi" if multi else "solo"))
                if not ok:
                    fail += 1
                    print(out)
        # (s292 mp1b) the Multiplayer launcher refuses without friends or without a key (the game is not started)
        for i, (label, kw, exp) in enumerate([("no friends yet", dict(peers=gameside.PLACEHOLDER), "nopeers"),
                                              ("PEERS emptied by hand", dict(peers=""), "nopeers"),
                                              ("no room key", dict(key=""), "nokey"),
                                              ("3 friends, a port, no release", dict(peers="100.1.1.1:7790,100.2.2.2:7791,100.3.3.3:7790", release=""), "start"),
                                              # (s292 review M1) a hand-typed key with cmd specials reaches the game whole
                                              ("hand-typed key with & ( ) ^", dict(key="tom & jerry (1999) ^x"), "start"),
                                              # (s292 review H1) no kairi_env.txt; one that also says NET=0 (the launcher wins)
                                              ("no bin/kairi_env.txt", dict(kenv=None), "start"),
                                              ("kairi_env.txt with SOLO=1 + NET=0", dict(kenv=mkzip.KAIRI_ENV_GITHUB + "SAVAGEWIND_SORA_NET=0\n"), "start")]):
            ok, out = run_one(os.path.join(base, "m%d" % i), "all & ( ) ! ^ % ' , ; = x", True, fake, expect=exp, **kw)
            print("%-4s %-30s %-6s %s" % ("OK" if ok else "FAIL", "multi", "multi", label))
            if not ok:
                fail += 1
                print(out)
        pre = [("data complete, no manifest (check skipped)", dict(), "start"),
               ("data complete, BUILD_ID matches", dict(manifest_id="f9088e2d0399c69c", build_id="f9088e2d0399c69c"), "start"),
               ("BUILD_ID differs", dict(manifest_id="f9088e2d0399c69c", build_id="0123456789abcdef"), "otherversion"),
               ("BUILD_ID file missing", dict(manifest_id="f9088e2d0399c69c"), "otherversion"),
               ("manifest without build_id (check skipped)", dict(manifest_id=""), "start"),
               # (s223) Savage Wind's version + its game code id
               ("Savage Wind moved on to 0.5.4", dict(swv="0.5.4-alpha.1"), "swversion"),
               ("Savage Wind 0.4.1 (no sw-manifest.txt)", dict(swv=None), "swversion"),
               ("game id matches", dict(gid="7689ce31c1953be6", have_gid="7689ce31c1953be6"), "start"),
               ("game id differs", dict(gid="7689ce31c1953be6", have_gid="1111111111111111"), "gameid"),
               ("game id file gone from Savage Wind", dict(gid="7689ce31c1953be6"), "gameid"),
               ("no data/GAME_ID (check skipped)", dict(have_gid="1111111111111111"), "start")]
        pre += [("missing " + k, dict(missing=k), "incomplete") for k in gameside.KEY_FILES]
        for name in ("all & ( ) ! ^ % ' , ; = x", "with space"):
            for multi in (False, True):
                for i, (label, kw, exp) in enumerate(pre):
                    ok, out = run_one(os.path.join(base, "q%d%d%d" % (NAMES.index(name) if name in NAMES else 99, multi, i)), name, multi, fake,
                                      expect=exp, **kw)
                    print("%-4s %-30s %-6s %s" % ("OK" if ok else "FAIL", name[:30], "multi" if multi else "solo", label))
                    if not ok:
                        fail += 1
                        print(out)
        for name in NAMES:
            for short in (False, True):
                ok, out = run_bugreport(os.path.join(base, "b%d%d" % (NAMES.index(name), short)), name, short)
                print("%-4s %-30s %s" % ("OK" if ok else "FAIL", name, "bug report" + (" (8.3 path)" if short else "")))
                if not ok:
                    fail += 1
                    print(out)
    finally:
        if "--keep" not in sys.argv:
            shutil.rmtree(base, ignore_errors=True)
    print("failures:", fail)
    return 1 if fail else 0


if __name__ == "__main__":
    sys.exit(main())
