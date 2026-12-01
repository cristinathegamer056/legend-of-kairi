"""Legend of Kairi installer (Sora in BotW, s168): a local web page shown in an Edge app window, driven by the kit's own Python.

  <kit>/python/pythonw.exe -E -P tools/installer/installer.py [--root <install dir>] [--kit <kit dir>]
        [--kh2img <Image/dt or Image/en override, dev>] [--port N] [--browser]

- Serves tools/installer/ui on 127.0.0.1 (random port, a random token guards the API) and opens it with
  msedge --app (own profile in <root>/.installer-ui, so the window is its own process: closing it ends the installer
  and stops a running build; the build resumes from its done markers next time).
- The player picks two folders: Savage Wind (swsetup.SW_WANT, or an older one it upgrades; with its game files set up:
  extracted/romfs) and the Steam or Epic
  KINGDOM HEARTS HD 1.5+2.5 ReMIX folder (found through Steam or the Epic launcher by itself when it can). Nothing else is asked.
- Install = tools/sorabuild/sorabuild.py all (kit mode, kh2img) into <root>/data with scratch <root>/work, then
  verify.py --expect manifest.json (every file = the reference build). Game files are only read, never written.
- (s183) Update: the player can pick an OLDER Legend of Kairi folder instead; this release's program files replace the old ones there
  and only the data files that changed are rebuilt (update.py), then the same build / verify / game side run in that folder.
Paths: <root> defaults to the folder above tools/ (the unpacked friend zip); the kit to <root>/kit.
"""
import argparse
import collections
import hashlib
import hmac
import http.server
import json
import mimetypes
import os
import re
import secrets
import shutil
import socketserver
import subprocess
import sys
import threading
import time
import urllib.parse

HERE = os.path.dirname(os.path.abspath(__file__))
UI = os.path.join(HERE, "ui")
SBDIR = os.path.normpath(os.path.join(HERE, "..", "sorabuild"))
DEFAULT_VERSION = "0.1.0-alpha"   # same default as mkzip --version; the release's manifest.json wins
VERSION = DEFAULT_VERSION + "-dev"
KH2_DIRNAME = "KINGDOM HEARTS -HD 1.5+2.5 ReMIX-"
KH2_EXE = "KINGDOM HEARTS II FINAL MIX.exe"
# the KH2 FM exes the mod data can be built from (fxrec_ldr.h KH2_RVAS has an address column for each) -> store, image dir
KH2_BUILDS = {"2548F1191FE6587A34947952763CE6BB4F3B5C1A": ("Steam", "dt"),
              "F9758C7782C4DD03C5BF8A4BCCE9D897CB21CD62": ("Epic", "en")}
GAME_VERSION = "1.9.0"      # the BotW version the mod is built for
NEED_UPDATE_GB = 5         # (s183) stage + old copies of the program files (~1.1 GB) + the steps that re-run (GUESS: fxrec needs more)
RELEASE = os.path.normpath(os.path.join(HERE, "..", ".."))   # this download's folder (bin/ kit/ tools/ manifest.json)
NEED_DISK_GB = 15          # s168kit4 (exact KH2 list): work 4.8 GB + data 2.8 GB at the end; + room for the fx recordings while they run (GUESS)
WINDOW_TITLE = "Legend of Kairi"

sys.path.insert(0, SBDIR)
sys.path.insert(0, HERE)
import gameside   # noqa: E402  (the last step: bin/ + the launcher)
import pkgkind    # noqa: E402  (s293 twopkg: this download = single player or multiplayer: manifest.json "multiplayer")
import swsetup    # noqa: E402  (s223: the Savage Wind version check + the in-place upgrade; s254: 0.6.0, from 0.5.3 / 0.4.1)
SW_VERSION = swsetup.SW_WANT     # (s254) Savage Wind 0.6.0-alpha.6; a 0.5.3-alpha.5 / 0.4.1-alpha.4 folder is upgraded in place first
import update     # noqa: E402  (s183: update an older install in place)
import kitdrop    # noqa: E402  (s291: an update with another kit drops only the changed tools' steps)
import sb as _sb  # noqa: E402  (s291: sb.KIT_STEPS)
import uisfx      # noqa: E402  (s184: menu sounds from the player's own KH2)
import setupguard  # noqa: E402  (s288 K8: tools/sorabuild/setupguard.py, the Wine check)
try:
    import sorabuild as _sbmain   # EST (seconds per step) for the progress weights
    EST = dict(_sbmain.EST)
except Exception:
    EST = {}

PHASES = [("kh2", "Unpack the KH2 files the mod needs"), ("bakes", "Bake Sora, the Drive Forms, the party and the summons"),
          ("fxrec", "Record the KH2 effects"), ("fx", "Build the effect and sound packs"),
          ("other", "Build the HUD, sounds, text and logos"), ("verify", "Check every file"),
          ("game", "Set up the game program and the launcher")]
GROUP_PHASE = {"bakes": "bakes", "fxrec": "fxrec", "fx": "fx", "hud": "other", "levels": "other", "logo": "other", "ragmap": "other", "ours": "other", "sounds": "other", "nethorse": "other"}
OPTIN_KEYS = ("nethorse",)   # (neon s304-6) opt-in sorabuild steps a GitHub release may turn on via manifest.json data.optin (matching melty-setup/build.py)


def data_optin(root):
    """(neon s304-6) the opt-in sorabuild steps this release turns ON: manifest.json data.optin (mkzip --optin),
    filtered to known OPTIN_KEYS; [] when absent or unreadable."""
    try:
        with open(os.path.join(root, "manifest.json"), encoding="utf-8") as f:
            got = json.load(f).get("data", {}).get("optin") or []
    except (OSError, ValueError, AttributeError):
        return []
    return [k for k in OPTIN_KEYS if isinstance(got, list) and k in got]
PHASE_W = {"kh2": 5, "verify": 25, "game": 2, "copy": 3, "sw": 2}
COPY_PHASE = ("copy", "Bring the program files up to date")     # (s183) update only, before the others
SW_PHASE = ("sw", "Get Savage Wind %s ready" % SW_VERSION)    # (s223) always first: an older folder is upgraded in place here
SW_UPGRADE_W = 30          # (s223) the phase's weight when it upgrades (download + unpack + stock's game code build, GUESS)
NEED_SW_GB = 6             # (s223) upgrade: the stock zip + its unpacked files + the new game code and shader caches. (s226 review
#                            G4: was 2) stock's setup itself refuses to build the game code under 5 GB free: ask before the folder is touched
WORK_FOR = "made-for.txt"  # (s223, the s221 Melty fix) in work/: the release whose build made work/done's markers + its state
PAR = 2.8    # (s168) serial step seconds / wall seconds of the parallel build (s168kit3: 36.5 min of steps in 12.9 min, jobs 3)


# ------------------------------------------------------------------------------------------------ checks
def sha1(path):
    h = hashlib.sha1()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 22), b""):
            h.update(b)
    return h.hexdigest().upper()


def check_sw(path):
    """-> (ok, message, info). Savage Wind folder: savagewind.exe + extracted/romfs (its own 'set up game files' done).
    (s223, s254) swsetup.SW_WANT = ready; 0.5.3-alpha.5 (Legend of Kairi 0.1.5 - 0.1.10's version), 0.4.1-alpha.4 (0.1.4's)
    or an upgrade that was cut off = ok with info["upgrade"]: the install's first phase brings it up to SW_WANT in place
    (swsetup.py); any other version = refused, nothing changed."""
    if not path:
        return False, "Choose your Savage Wind folder.", {}
    if not path.isascii():
        return False, ("This folder's path has letters Windows programs here cannot handle. Move your Savage Wind folder to a path "
                       "with plain letters only, for example C:/Games/Savage Wind, then choose it again."), {}
    if not os.path.isfile(os.path.join(path, "savagewind.exe")):
        return False, "No savagewind.exe in this folder. Choose the folder you unpacked Savage Wind %s into." % SW_VERSION, {}
    kind = swsetup.sw_kind(path)
    refuse = swsetup.kind_message(kind)
    if refuse:
        return False, refuse, {"kind": kind}
    upgrade = kind != swsetup.READY
    have = SW_VERSION if not upgrade else (swsetup.UPGRADE_FROM.get(kind) or "(upgrade to %s started)" % SW_VERSION)
    data = os.environ.get("SAVAGEWIND_DATA_ROOT") or path
    romfs = os.path.join(data, "extracted", "romfs")
    if not os.path.isfile(os.path.join(romfs, "Pack", "Bootup.pack")):
        return False, ("Savage Wind %s is here, but its game files are not set up yet. Start Savage Wind once, choose your "
                       "game files folder and let it finish, then come back." % have), {"kind": kind}
    ver = game_version(romfs)
    if ver and ver != GAME_VERSION:
        return False, "Legend of Kairi needs Breath of the Wild %s; your Savage Wind has %s." % (GAME_VERSION, ver), {"kind": kind}
    msg = "Savage Wind %s with your game files." % have
    if upgrade:
        msg += (" The installer brings it up to Savage Wind %s first: it downloads Savage Wind %s (%.0f MB), unpacks it into this "
                "folder and keeps your game files, saves and settings (about 15 minutes more)."
                % (SW_VERSION, SW_VERSION, swsetup.STOCK["size"] / 1e6))
        # (s254) what stops working in that folder: 0.5.3 = an older Legend of Kairi install that is not updated with it;
        # 0.4.1 = 0.1.4's co-op. (s255) A cut-off upgrade: its journal says where it started.
        frm = swsetup.journal_from(path, kind, swsetup.read_journal(path))
        msg += (" An older Legend of Kairi that plays from this folder will not start any more until it is updated too "
                "(Update an existing install)." if frm == swsetup.SW_PREV else
                " Legend of Kairi 0.1.4's co-op will no longer run from this folder.")
    if not ver:
        msg += " (Could not read the game version: Legend of Kairi needs Breath of the Wild %s.)" % GAME_VERSION
    return True, msg, {"romfs": romfs.replace("\\", "/"), "game_version": ver, "kind": kind, "upgrade": upgrade}


def game_version(romfs):
    """the BotW version of the extracted game files: romfs/System/Version.txt (the file Savage Wind itself reads), '' when unreadable"""
    try:
        with open(os.path.join(romfs, "System", "Version.txt"), "rb") as f:
            raw = f.read(64)
    except OSError:
        return ""
    m = re.fullmatch(r"(\d+(?:\.\d+){1,3})", raw.decode("ascii", "replace").strip())
    return m.group(1) if m else ""


def check_kh2(path):
    """-> (ok, message, info). The Steam or Epic KINGDOM HEARTS HD 1.5+2.5 ReMIX folder (the KH2 FM exe + Image/dt on Steam,
    Image/en on Epic; the packages are the same files). info: exe, img, dir, build ("Steam" / "Epic")."""
    if not path:
        return False, "Choose your KINGDOM HEARTS HD 1.5+2.5 ReMIX folder (Steam or Epic).", {}
    p = path
    if os.path.basename(p.rstrip("/\\")).lower() in ("dt", "en"):    # picked Image/dt or Image/en itself
        p = os.path.dirname(os.path.dirname(p.rstrip("/\\")))
    elif os.path.basename(p.rstrip("/\\")).lower() == "image":
        p = os.path.dirname(p.rstrip("/\\"))
    exe = os.path.join(p, KH2_EXE)
    imgs = [s for s in ("dt", "en") if os.path.isfile(os.path.join(p, "Image", s, "kh2_first.hed"))]
    if not os.path.isfile(exe) or not imgs:
        return False, "This is not the KINGDOM HEARTS HD 1.5+2.5 ReMIX folder (no %s / Image/dt or Image/en)." % KH2_EXE, {}
    build = KH2_BUILDS.get(sha1(exe))
    if not build:
        return False, ("Your %s is not the Steam or Epic release this mod is made for (other versions are not supported)."
                       % KH2_EXE), {}
    store, sub = build
    if sub not in imgs:
        return False, "This %s KINGDOM HEARTS folder has no Image/%s." % (store, sub), {}
    img = os.path.join(p, "Image", sub)
    return True, "KINGDOM HEARTS HD 1.5+2.5 ReMIX (%s)." % store, {"exe": exe.replace("\\", "/"), "img": img.replace("\\", "/"),
                                                                   "dir": p.replace("\\", "/"), "build": store}


def steam_kh2():
    """the Steam KH2 folder, from the registry + libraryfolders.vdf, or ''"""
    if sys.platform != "win32":
        return ""
    try:
        import winreg
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Software\Valve\Steam") as k:
            steam = winreg.QueryValueEx(k, "SteamPath")[0]
    except OSError:
        return ""
    libs = [steam]
    try:
        vdf = open(os.path.join(steam, "steamapps", "libraryfolders.vdf"), encoding="utf-8", errors="replace").read()
        libs += [m.replace("\\\\", "\\") for m in re.findall(r'"path"\s+"([^"]+)"', vdf)]
    except OSError:
        pass
    for lib in libs:
        d = os.path.join(lib, "steamapps", "common", KH2_DIRNAME)
        if os.path.isfile(os.path.join(d, KH2_EXE)):
            return os.path.normpath(d).replace("\\", "/")
    return ""


def epic_kh2():
    """the Epic Games Store KH2 folder, from the Epic launcher's install manifests (<ProgramData>/Epic/EpicGamesLauncher/Data/
    Manifests/*.item, json with InstallLocation): the first one holding the KH2 FM exe + Image/en, or ''"""
    if sys.platform != "win32":
        return ""
    d = os.path.join(os.environ.get("PROGRAMDATA") or "C:/ProgramData", "Epic", "EpicGamesLauncher", "Data", "Manifests")
    try:
        names = sorted(n for n in os.listdir(d) if n.lower().endswith(".item"))
    except OSError:
        return ""
    for n in names:
        try:
            with open(os.path.join(d, n), encoding="utf-8", errors="replace") as f:
                loc = json.load(f).get("InstallLocation") or ""
        except (OSError, ValueError, AttributeError):
            continue
        if loc and os.path.isfile(os.path.join(loc, KH2_EXE)) and os.path.isfile(os.path.join(loc, "Image", "en", "kh2_first.hed")):
            return os.path.normpath(loc).replace("\\", "/")
    return ""


def free_gb(path):
    p = path
    while p and not os.path.exists(p):
        p = os.path.dirname(p)
    try:
        return shutil.disk_usage(p or ".").free / 2**30
    except OSError:
        return None


def same_drive(a, b):
    return os.path.splitdrive(os.path.abspath(a))[0].lower() == os.path.splitdrive(os.path.abspath(b))[0].lower()


# ------------------------------------------------------------------------------------------------ (s223) whose work is in work/done?
def work_tag(release, kit):
    """the release a build belongs to: the data build id it makes (manifest.json) + the kit whose tools it copies (kit.json lists
    every kit tool's sources and files: a release that only fixes a tool has another tag too). The s221 Melty fix, ported."""
    try:
        bid = json.load(open(os.path.join(release, "manifest.json"), encoding="utf-8"))["data"]["build_id"]
    except (OSError, ValueError, KeyError, TypeError):
        bid = "none"
    try:
        with open(os.path.join(kit, "kit.json"), "rb") as f:
            k = hashlib.sha256(f.read()).hexdigest()[:16]
    except OSError:
        k = "none"
    return "%s kit %s" % (bid, k)


def _kit_of(tag):
    """the kit part of a work_tag ("<build id> kit <kit sha>" -> "<kit sha>"; "" when the tag has none)"""
    return tag.split(" kit ", 1)[1].strip() if " kit " in tag else ""


def read_work_for(work):
    """-> (tag, state) of work/made-for.txt; ("", "") when there is none (a build of 0.1.4 or older, or none yet)"""
    try:
        lines = open(os.path.join(work, WORK_FOR), encoding="utf-8", errors="replace").read(1024).splitlines()
    except OSError:
        return "", ""
    return (lines[0].strip() if lines else ""), (lines[1].strip() if len(lines) > 1 else "")


def write_work_for(work, tag, state):
    os.makedirs(work, exist_ok=True)
    p = os.path.join(work, WORK_FOR)
    with open(p + ".tmp", "w", encoding="utf-8", newline="\n") as f:
        f.write("%s\n%s\n" % (tag, state))
    os.replace(p + ".tmp", p)


def drop_other_release_work(work, tag, update_mode, log=print, kit=None, list_steps=None, old_kit_json=None):
    """(s223, the s221 Melty fix) work/done's markers say "this step's files are made": they hold only for the release whose
    tools made them. A build that was closed (or failed) part-way leaves them behind; a NEWER release started on that folder
    then skips those steps and keeps the old release's files and tools (0.1.6's Melty setup on 0.1.5's sorabake.exe: s221).
      same tag                      -> kept (the same release tried again carries on)
      other tag, state "running"    -> dropped (another release's build was cut off)
      other tag, state "done"       -> install: dropped; update: kept only when the KIT is the same (update.invalidate drops
                                       what changed between the two data builds); another kit = dropped
      no file, install              -> dropped (a folder with markers of a build from before this file existed)
      no file, update               -> dropped (a finished 0.1.4 or older install: its kit is unknown, so its tools are too)
    (s224 run B: the 0.1.4 -> new update kept cs_build's marker = 0.1.4's sorabake.exe in work/cs, which does not know the new
    Keyblades -> form_final FAILED, and every retry failed the same: update.invalidate only knows DATA changes, never tools.)
    Markers whose name starts with "_" (sorabuild's own bookkeeping, e.g. the KH2 extract) stay, as update.invalidate's "*".
    (s291, plan s282) update, other tag, state "done", another kit, and `kit` + `list_steps` given: when work/kit_used.json is the
    old tag's kit.json and only kit TOOLS changed, only the steps that copy those tools (sb.KIT_STEPS) + every step after them
    lose their marker (kitdrop.plan); anything else = dropped as above. With `kit`, work/kit_used.json = a byte copy of
    <kit>/kit.json (the kit whose tools make the markers from now on); without it, kit_used.json is removed.
    (s291 option 1) old_kit_json = the old install's kit.json in the update backup (<root>/.kairi-update/bak/kit/kit.json):
    stands in for a missing kit_used.json when its sha is the old tag's kit (kitdrop.plan checks; else dropped as above).
    Then made-for.txt = tag + "running". -> how many markers were dropped"""
    old, state = read_work_for(work)
    same_kit = bool(old) and _kit_of(old) == _kit_of(tag)
    drop = old != tag and (state == "running" or not update_mode or not same_kit)
    done = os.path.join(work, "done")
    used = os.path.join(work, kitdrop.KIT_USED)
    n = 0
    if drop and update_mode and state == "done" and kit and list_steps and os.path.isdir(done) and not update.is_reparse(done):
        try:
            markers, why = kitdrop.plan(_kit_of(old), _read_bytes(used), _read_bytes(os.path.join(kit, "kit.json")),
                                        getattr(_sb, "KIT_STEPS", {}), list_steps,
                                        bak_raw=_read_bytes(old_kit_json) if old_kit_json else None)
        except Exception as e:  # (s291 review 4) any surprise in the old kit record = drop all, as before s291
            markers, why = None, "kit record unreadable (%s): every step again" % type(e).__name__
        if markers is not None:
            drop = False
            for name in markers:      # step names (sb.KIT_STEPS + sorabuild --list), never a path
                p = os.path.join(done, name)
                if os.path.basename(name) == name and name not in (".", "..") and os.path.lexists(p):
                    update._rm(p)     # a link / junction is removed itself, never followed
                    n += 1
            log("[installer] another kit (%s): %d step marker(s) dropped (%s%s), the other steps keep theirs"
                % (why, n, ", ".join(markers[:8]) or "none", " + %d more" % (len(markers) - 8) if len(markers) > 8 else ""))
        else:
            log("[installer] another kit: every step runs again (%s)" % why)
    if drop and os.path.isdir(done) and not update.is_reparse(done):
        for name in os.listdir(done):
            if name.startswith("_"):
                continue
            p = os.path.join(done, name)
            if os.path.isdir(p) and not update.is_reparse(p):
                shutil.rmtree(p)
            else:
                os.remove(p)
            n += 1
        if n:
            log("[installer] %d step marker(s) of another build (%s) dropped: those steps run again with this release's tools"
                % (n, old or "made before %s existed" % WORK_FOR))
    write_kit_used(work, kit)
    write_work_for(work, tag, "running")
    return n


def _read_bytes(p):
    try:
        with open(p, "rb") as f:
            return f.read()
    except OSError:
        return None


def write_kit_used(work, kit):
    """(s291) work/kit_used.json = a byte copy of <kit>/kit.json (its sha256 = the kit part of the tag written next); no kit or
    no kit.json -> removed (a kit_used.json that does not match made-for.txt is never trusted anyway: kitdrop.plan checks)"""
    os.makedirs(work, exist_ok=True)
    p = os.path.join(work, kitdrop.KIT_USED)
    raw = _read_bytes(os.path.join(kit, "kit.json")) if kit else None
    if raw is None:
        if os.path.lexists(p) and not update.is_reparse(p):
            os.remove(p)
        return
    with open(p + ".tmp", "wb") as f:
        f.write(raw)
    os.replace(p + ".tmp", p)


# ------------------------------------------------------------------------------------------------ folder dialog (Windows)
def pick_folder(title, start=""):
    """the Windows folder picker (IFileOpenDialog, FOS_PICKFOLDERS) owned by our window; '' when cancelled"""
    import ctypes
    from ctypes import POINTER, byref, c_long, c_uint32, c_void_p, c_wchar_p, cast
    ole32, shell32, user32 = ctypes.windll.ole32, ctypes.windll.shell32, ctypes.windll.user32
    ole32.CoInitializeEx(None, 2)

    class GUID(ctypes.Structure):
        _fields_ = [("a", c_uint32), ("b", ctypes.c_uint16), ("c", ctypes.c_uint16), ("d", ctypes.c_ubyte * 8)]

    def guid(s):
        g = GUID()
        ole32.CLSIDFromString(c_wchar_p(s), byref(g))
        return g

    def call(obj, idx, *args, argtypes=()):
        vt = cast(obj, POINTER(POINTER(c_void_p)))[0]
        fn = ctypes.WINFUNCTYPE(c_long, c_void_p, *argtypes)(vt[idx])
        return fn(obj, *args) & 0xFFFFFFFF

    dlg = c_void_p()
    if ole32.CoCreateInstance(byref(guid("{DC1C5A9C-E88A-4dde-A5A1-60F82A20AEF7}")), None, 1,
                              byref(guid("{d57c7288-d4ad-4768-be02-9d969532d960}")), byref(dlg)) & 0xFFFFFFFF:
        raise OSError("folder dialog not available")
    try:
        opts = c_uint32()
        call(dlg, 10, byref(opts), argtypes=(POINTER(c_uint32),))
        call(dlg, 9, opts.value | 0x20 | 0x40 | 0x800, argtypes=(c_uint32,))     # PICKFOLDERS FORCEFILESYSTEM PATHMUSTEXIST
        call(dlg, 17, title, argtypes=(c_wchar_p,))
        if start and os.path.isdir(start):
            item = c_void_p()
            if not shell32.SHCreateItemFromParsingName(c_wchar_p(os.path.normpath(start)), None,
                                                       byref(guid("{43826d1e-e718-42ee-bc55-a1e261c37bfe}")), byref(item)):
                call(dlg, 12, item, argtypes=(c_void_p,))
                call(item, 2)
        owner = user32.FindWindowW(None, c_wchar_p(WINDOW_TITLE))
        hr = call(dlg, 3, owner or None, argtypes=(c_void_p,))
        if hr == 0x800704C7:        # cancelled
            return ""
        if hr:
            raise OSError("folder dialog failed (%08x)" % hr)
        res = c_void_p()
        hr = call(dlg, 20, byref(res), argtypes=(POINTER(c_void_p),))
        if hr or not res.value:
            raise OSError("folder dialog gave no result (%08x)" % hr)
        name = c_wchar_p()
        call(res, 5, 0x80058000, byref(name), argtypes=(c_uint32, POINTER(c_wchar_p)))     # SIGDN_FILESYSPATH
        out = name.value or ""
        ole32.CoTaskMemFree(name)
        call(res, 2)
        return out.replace("\\", "/")
    finally:
        call(dlg, 2)


# ------------------------------------------------------------------------------------------------ job object (Windows)
def make_job():
    """(s168 review) a job with KILL_ON_JOB_CLOSE: every build process (and the tools it starts) dies with the installer,
    even when the installer is killed or crashes, so a later Install never races an orphaned build"""
    if sys.platform != "win32":
        return None
    import ctypes
    from ctypes import wintypes
    k32 = ctypes.windll.kernel32
    k32.CreateJobObjectW.restype = wintypes.HANDLE

    class BASIC(ctypes.Structure):
        _fields_ = [("a", ctypes.c_int64), ("b", ctypes.c_int64), ("LimitFlags", wintypes.DWORD), ("c", ctypes.c_size_t),
                    ("d", ctypes.c_size_t), ("e", wintypes.DWORD), ("f", ctypes.c_size_t), ("g", wintypes.DWORD), ("h", wintypes.DWORD)]

    class EXT(ctypes.Structure):
        _fields_ = [("basic", BASIC), ("io", ctypes.c_uint64 * 6), ("p1", ctypes.c_size_t), ("p2", ctypes.c_size_t),
                    ("p3", ctypes.c_size_t), ("p4", ctypes.c_size_t)]
    job = k32.CreateJobObjectW(None, None)
    if not job:
        return None
    info = EXT()
    info.basic.LimitFlags = 0x2000          # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
    if not k32.SetInformationJobObject(wintypes.HANDLE(job), 9, ctypes.byref(info), ctypes.sizeof(info)):   # extended limits
        return None
    return job


def job_add(job, proc):
    if job and sys.platform == "win32":
        import ctypes
        from ctypes import wintypes
        ctypes.windll.kernel32.AssignProcessToJobObject(wintypes.HANDLE(job), wintypes.HANDLE(int(proc._handle)))


def recover_after_bad_verify(root, bad_lines, prev_bad=None):
    """(s178 M2) verify.py printed DIFF / MISSING / NOT IN lines ("<group> <file> <status>"). The done markers would make every later
    Install skip all steps and fail the same way, so: delete the wrong data files (a step whose output is gone counts as not done and
    re-runs, with the steps that depend on it). Nothing identifiable -> clear every marker. -> (plain message, set of the bad files).
    The same files wrong again after a rebuild -> this PC builds them differently (not a broken file): say so."""
    root = root.replace("\\", "/")
    files = set()
    for l in bad_lines:
        m = re.match(r"\S+\s+(\S+)\s+(DIFF|MISSING|NOT IN)", l)
        if m:
            files.add(m.group(1))
    removed = 0
    for rel in sorted(files):
        p = update.safe_member(os.path.join(root, "data"), rel)      # (s185 sec) not through a junction / symlink
        if not p:
            continue
        try:
            os.remove(p)
            removed += 1
        except OSError:
            pass
    if not files:
        done = os.path.join(root, "work", "done")
        if os.path.isdir(done) and not update.is_reparse(done):
            for n in os.listdir(done):
                try:
                    os.remove(os.path.join(done, n))
                except OSError:
                    pass
    if prev_bad and files and files <= prev_bad:
        return ("Some files still did not come out right after rebuilding them. This PC seems to build them differently. "
                "Please send the files in the work\\logs folder to the mod author (tvllerr). (%d file(s): %s)" % (len(files), ", ".join(sorted(files)[:3])), files)
    return ("Some files did not come out right; press Install again to rebuild them. (%d file(s): %s)"
            % (len(files), ", ".join(sorted(files)[:3])), files)


def update_after_bad_verify(root, msg):
    """(s183) verify failed after an update: old work/ files may not fit the new steps, so the next Update rebuilds every step in that
    folder (the KH2 extract stays). -> the message for the player"""
    done = os.path.join(root, "work", "done")
    if os.path.isdir(done) and not update.is_reparse(done):
        for n in os.listdir(done):
            if not n.startswith("_"):
                try:
                    os.remove(os.path.join(done, n))
                except OSError:
                    pass
    if "build them differently" in msg:
        return msg
    tail = (" (" + msg.split("(", 1)[1]) if "(" in msg else ""
    return "Some files did not come out right after the update. Press Update again: this time it rebuilds every file (about 15 minutes)." + tail


# ------------------------------------------------------------------------------------------------ state + build
class State:
    def __init__(self, a):
        self.lock = threading.Lock()
        self.root = os.path.abspath(a.root).replace("\\", "/")
        global VERSION
        try:   # the release's manifest.json (written by mkzip --version) is the one source of the version
            VERSION = json.load(open(os.path.join(self.root, "manifest.json"), encoding="utf-8"))["version"]
        except (OSError, ValueError, KeyError):
            pass
        # (s293 twopkg) the multiplayer download (mkzip --multiplayer) has the Invite friends box; the single-player one has none
        try:
            self.multiplayer = pkgkind.is_multi(json.load(open(os.path.join(self.root, "manifest.json"), encoding="utf-8")))
        except (OSError, ValueError):
            self.multiplayer = False
        self.kit = os.path.abspath(a.kit or os.path.join(self.root, "kit")).replace("\\", "/")
        self.kh2img_dev = a.kh2img
        self.stock_zip = getattr(a, "stock_zip", None)   # (s223, dev / tests) a local copy of the stock Savage Wind zip (its sha256 is still checked)
        self.status = "setup"          # setup | running | verifying | done | failed | cancelled
        self.sw = {"path": "", "ok": False, "msg": "", "info": {}}
        self.kh2 = {"path": "", "ok": False, "msg": "", "info": {}, "auto": False}
        self.sfx, self.sfx_busy = False, False      # s184: menu sounds extracted from the player's KH2 (uisfx), served as /sfx/<name>
        self.log, self.seq = collections.deque(maxlen=600), 0
        self.proc, self.t0, self.t1 = None, None, None
        self.gen, self.thread, self.job = 0, None, make_job()     # gen: a Stop + new Install never mixes two runs
        self.pick_lock = threading.Lock()
        self.steps = {}                # name -> {"group", "phase", "w", "state": todo|run|done|skip}
        self.phase_state = {k: "wait" for k, _ in PHASES}
        self.error, self.build_id = "", ""
        self.launchers = {}
        self.desktop_dir = ""          # (s185) tests only: where /api/shortcut puts the .lnk instead of the real Desktop (never set by the page)
        self.mode = "install"          # install | update (s183: the build runs in self.upd's folder)
        self.upd = {"path": "", "ok": False, "msg": "", "info": {}}
        self.settings_file = os.path.join(self.root, ".installer-ui", "choices.json")
        try:
            prev = json.load(open(self.settings_file, encoding="utf-8"))
        except (OSError, ValueError):
            prev = {}
        self.set_sw(prev.get("sw", ""))
        # (s292 mp1b, neon s304-7) the "Invite friends" box: {"peers", "key", "name", "port"} (also kept in the Multiplayer .bat);
        # friends_now = saved in this run (wins over the .bat when the launchers are written); friends_gen = a save counter
        fr = prev.get("friends") if isinstance(prev.get("friends"), dict) else {}
        self.friends = gameside.clean_settings(fr)                                  # (s292 review L2) checked again on load
        self.friends_now, self.friends_gen, self.mine_cache = False, 0, (0.0, None)
        # (s292 review L5) a Save made while a run wrote the launchers: put into an existing launcher when that run ends any way
        self.friends_pending = False
        kh = prev.get("kh2") or steam_kh2() or epic_kh2()
        self.set_kh2(kh, auto=bool(kh and not prev.get("kh2")))
        if os.path.isdir(os.path.join(self.root, "work", "done")) and any(
                n for n in os.listdir(os.path.join(self.root, "work", "done")) if not n.startswith("_")):
            self.status = "setup"
            self.resumable = True
        else:
            self.resumable = False

    def save_choices(self, path=None):
        path = path or self.settings_file
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            json.dump({"sw": self.sw["path"], "kh2": self.kh2["path"], "friends": getattr(self, "friends", {})}, f)

    # (s183) update an older install
    def set_upd(self, p):
        ok, msg, info = update.detect(p, RELEASE, VERSION) if p else (False, "", {})
        self.upd = {"path": info.get("root", p) if ok else p, "ok": ok, "msg": msg, "info": info}
        if ok:      # the old install's game folders, when they still check out (else the player picks them here)
            if info.get("sw") and check_sw(info["sw"])[0]:
                self.set_sw(info["sw"])
            if info.get("kh2") and check_kh2(info["kh2"])[0]:
                self.set_kh2(info["kh2"])

    def in_download(self):
        """(s184) this release sits in <older install>/.kairi-download/ (unpacked there by Update.bat)"""
        return (os.sep + update.DL + os.sep).lower() in (os.path.normpath(self.root) + os.sep).lower()

    def updating(self):
        return self.upd["ok"] and bool(self.upd["path"])

    def dest(self):
        """the folder the build writes into: this one, or the old install being updated"""
        if self.mode == "update" or (self.status not in ("running", "verifying") and self.updating()):
            return self.upd["path"]
        return self.root

    def phases(self):
        return [SW_PHASE] + ([COPY_PHASE] if self.mode == "update" else []) + PHASES

    @property
    def sbdir(self):
        """the sorabuild that builds: this release's own, or (update) the copy just put into the old folder"""
        return os.path.join(self.dest(), "tools", "sorabuild").replace(chr(92), "/") if self.mode == "update" else SBDIR

    def set_sw(self, p):
        ok, msg, info = check_sw(p) if p else (False, "", {})
        self.sw = {"path": p, "ok": ok, "msg": msg, "info": info}

    def set_kh2(self, p, auto=False):
        ok, msg, info = check_kh2(p) if p else (False, "", {})
        self.kh2 = {"path": p, "ok": ok, "msg": msg, "info": info, "auto": auto}
        self.sfx = bool(ok and uisfx.ready(self.root) and uisfx.cached(self.root, info["img"]))
        if ok and not self.sfx:
            self.start_sfx(info["img"])

    def start_sfx(self, img):
        """s184: extract the menu sounds in a background thread (about 1 s; never while the build runs); any failure = silent"""
        if self.sfx_busy or self.status in ("running", "verifying"):
            return
        self.sfx_busy = True
        uisfx.JOB = self.job

        def work():
            try:
                ok = uisfx.build(self.root, img, self.kit, log=lambda s: self.add_log("[sounds] " + s))
                if self.kh2.get("info", {}).get("img") == img:
                    self.sfx = bool(ok)
            except Exception:
                pass
            finally:
                self.sfx_busy = False
                # (s184 review) the KH2 folder changed while we worked: do the current one (else sounds stay off all session)
                cur = self.kh2.get("info", {}).get("img") if self.kh2.get("ok") else None
                if cur and cur != img and not self.sfx:
                    self.start_sfx(cur)
        threading.Thread(target=work, daemon=True).start()

    def add_log(self, line):
        with self.lock:
            self.seq += 1
            self.log.append((self.seq, line))

    def disk(self):
        g = free_gb(self.dest())
        need = NEED_UPDATE_GB if self.updating() else NEED_DISK_GB
        ok = g is None or g >= need
        if self.sw.get("info", {}).get("upgrade") and self.sw["path"]:   # (s223) the Savage Wind upgrade writes into the Savage Wind folder
            if same_drive(self.dest(), self.sw["path"]):
                need += NEED_SW_GB
                ok = g is None or g >= need
            else:
                gs = free_gb(self.sw["path"])
                ok = ok and (gs is None or gs >= NEED_SW_GB)
        return {"free": None if g is None else round(g, 1), "need": need, "ok": ok}

    def snapshot(self, since):
        with self.lock:
            lines = [l for s, l in self.log if s > since]
            phases = []
            for k, label in self.phases():
                st = [s for s in self.steps.values() if s["phase"] == k and s["state"] != "skip"]
                w = sum(s["w"] for s in st) or (PHASE_W.get(k, 0) if k in ("copy", "kh2", "verify", "game", "sw") else 0)
                dw = sum(s["w"] for s in st if s["state"] == "done")
                ps = self.phase_state.get(k, "wait")
                frac = 1.0 if ps == "done" else (dw / w if w else 0.0)
                phases.append({"key": k, "label": label, "state": ps, "frac": round(frac, 3),
                               "running": [n for n, s in self.steps.items() if s["phase"] == k and s["state"] == "run"]})
            fixed = [k for k, _ in self.phases() if k in PHASE_W]
            pw = dict(PHASE_W, sw=SW_UPGRADE_W if self.sw.get("info", {}).get("upgrade") else PHASE_W["sw"])
            tot = sum(s["w"] for s in self.steps.values() if s["state"] != "skip") + sum(pw[k] for k in fixed)
            done = sum(s["w"] for s in self.steps.values() if s["state"] == "done") + \
                sum(pw[k] for k in fixed if self.phase_state.get(k) == "done")
            frac = done / tot if tot else 0.0
            el = (time.time() - self.t0) if self.t0 and self.status in ("running", "verifying") else \
                ((self.t1 - self.t0) if self.t0 and self.t1 else 0)
            eta = self._eta(el) if self.status in ("running", "verifying") else None
            return {"version": VERSION, "status": self.status, "root": self.dest(), "sw": self.sw, "kh2": self.kh2, "sfx": self.sfx,
                    "mode": self.mode, "upd": self.upd, "updating": self.updating(), "dlonly": self.in_download(),
                    "disk": self.disk(), "resumable": self.resumable, "phases": phases, "frac": round(frac, 4),
                    "elapsed": round(el), "eta": None if eta is None else round(eta), "error": self.error,
                    "build_id": self.build_id, "launchers": self.launchers, "seq": self.seq, "lines": lines, "sw_version": SW_VERSION,
                    "sw_upgrade": bool(self.sw.get("info", {}).get("upgrade")), "friends": self.friends_summary(),
                    "multiplayer": self.multiplayer}

    def friends_summary(self):
        """(s292 mp1b) for the setup row: how many friends + whether a room key is set (never the values: the state is polled)"""
        if not self.multiplayer:    # (s293 twopkg) the single-player download: no box
            return {"n": 0, "key": False}
        try:
            peers, key = gameside.multi_values(self.dest(), dict(self.friends, now=self.friends_now))
        except Exception:  # noqa: BLE001 - a summary only
            return {"n": 0, "key": False}
        return {"n": 0 if peers == gameside.PLACEHOLDER else len([p for p in peers.split(",") if p.strip()]), "key": bool(key)}

    def _eta(self, el):
        """seconds left: the rest of the serial work / PAR, never less than the longest step still to finish, scaled by
        this PC's speed (EST vs the real seconds of the finished steps). None in the first minute."""
        if el < 60:
            return None
        now = time.time()
        est = [(s["w"], s["secs"]) for s in self.steps.values() if s["state"] == "done" and s.get("secs")]
        speed = min(3.0, max(0.3, sum(e for e, _ in est) / sum(a for _, a in est))) if len(est) >= 3 else 1.0
        left, longest = 0.0, 0.0
        for s in self.steps.values():
            if s["state"] in ("todo", "run"):
                r = s["w"] - ((now - s["t"]) * speed if s["state"] == "run" and s.get("t") else 0)
                r = max(r, 0.1 * s["w"])
                left += r
                longest = max(longest, r)
        if self.phase_state["kh2"] != "done":
            left += PHASE_W["kh2"]
        rest = max(left / PAR, longest) / speed
        return rest + (PHASE_W["verify"] if self.phase_state["verify"] != "done" else 0) + PHASE_W["game"]

    # -------------------------------------------------------------------------------------------- build
    def config(self):
        root = self.dest()
        kit = (root + "/kit") if self.mode == "update" else self.kit
        cfg = {"kit": kit, "kh2img": self.kh2img_dev or self.kh2["info"]["img"], "romfs": self.sw["info"]["romfs"],
               "out": root + "/data", "work": root + "/work", "fx": "fxrec", "sounds": "recipe", "fx_keep": "used",
               "kh2exe": self.kh2["info"]["exe"],
               # pose = kh2: the motions that switch a constraint (Guard's left hand, 18 Sora + 29 Drive Form motions) from
               # KH2's own motion code (step kh2mot, needs kh2exe); the rest stay OpenKH's emulator. Deck (install.sh) stays emu.
               # (s291) was "emu" until the user played the kh2 poses (PR #64); (s292) he did ("everything works good"): "kh2".
               # It goes WITH manifest.thispc.json's 14 kh2 pose / hit hashes (build id 45c0a1787e1e6909): change one = change
               # both, or the installer's verify step fails every Windows install.
               "pose": "kh2"}
        for k in data_optin(self.root):   # (neon s304-6) e.g. nethorse: bake the 67 friend-horse overlay files when manifest.json data.optin lists it
            cfg[k] = True
        p = os.path.join(root, "work", "install_config.json")
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "w", encoding="utf-8", newline="\n") as f:
            json.dump(cfg, f, indent=1)
        return p

    def _popen(self, args):
        """a hidden console of its own: the console tools sorabuild starts share it (no window pops up per tool)"""
        sysroot = os.environ.get("SYSTEMROOT", r"C:\Windows")
        env = {k: v for k, v in os.environ.items() if not k.upper().startswith("PYTHON")}
        env["PATH"] = os.pathsep.join([os.path.join(sysroot, "System32"), sysroot,
                                       os.path.join(sysroot, "System32", "WindowsPowerShell", "v1.0")])
        env["PYTHONUTF8"] = "1"
        kw = {}
        if sys.platform == "win32":
            si = subprocess.STARTUPINFO()
            si.dwFlags |= subprocess.STARTF_USESHOWWINDOW
            si.wShowWindow = 0
            kw = {"startupinfo": si, "creationflags": subprocess.CREATE_NEW_CONSOLE}
        return subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                                env=env, cwd=self.sbdir, **kw)

    def kit_python(self):
        return os.path.join(self.kit, "python", "python.exe")     # (update: this release's kit python runs the copy in the old folder)

    def start(self):
        with self.lock:
            if self.status in ("running", "verifying") or (self.thread and self.thread.is_alive()) or self.proc:
                return "the last install is still stopping - try again in a moment"
            if not (self.sw["ok"] and self.kh2["ok"]):
                return "choose both folders first"
            if not self.disk()["ok"]:
                return "not enough free disk space"
            self.mode = "update" if self.updating() else "install"
            if self.mode == "install" and self.in_download():
                # (s184 review) Update.bat unpacked this release inside an older install: a full install here would be deleted by
                # the next Update.bat; it may only update its parent folder
                return (self.upd["msg"] or "This copy was downloaded by Update Legend of Kairi.bat and can only update the folder "
                        "it was downloaded into.")
            if self.mode == "update":
                d = self.upd["path"]
                ok, msg, _ = update.detect(d, RELEASE, VERSION)      # again: the folder may have changed since it was picked
                busy = msg if not ok else update.busy_message(d)
                if not busy and not acquire_lock(d):
                    busy = "Another installer is working on that folder. Close it first."
                if busy:
                    self.mode = "install"
                    return busy
            self.status, self.error, self.build_id = "running", "", ""
            self.t0, self.t1 = time.time(), None
            self.phase_state = {k: "wait" for k, _ in self.phases()}
            self.steps = {}
            self.gen += 1
            self.thread = threading.Thread(target=self._run, args=(self.gen,), daemon=True)
        self.save_choices()
        self.thread.start()
        return ""

    def _live(self, gen):
        return self.gen == gen and self.status != "cancelled"

    def _spawn(self, gen, args):
        """start a build process for run <gen>, unless that run was stopped meanwhile (then None)"""
        with self.lock:
            if not self._live(gen):
                return None
            p = self._popen(args)
            job_add(self.job, p)
            self.proc = p
            return p

    def _drain(self, p, sink):
        for raw in p.stdout:
            sink(raw.decode("utf-8", "replace").rstrip())
        rc = p.wait()
        with self.lock:
            if self.proc is p:
                self.proc = None
        return rc

    def _list_steps(self, cfgp, raw=False):
        r = subprocess.run([self.kit_python(), "-E", "-P", os.path.join(self.sbdir, "sorabuild.py"), "--config", cfgp, "--list"],
                           capture_output=True, text=True, cwd=self.sbdir,
                           creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        if r.returncode:
            self.add_log("[installer] sorabuild --list failed (%d): %s" % (r.returncode, (r.stderr or r.stdout).strip()[-400:]))
            if raw:
                raise RuntimeError("The build tools did not start (see the details).")
        if raw:
            return r.stdout
        steps = {}
        for ln in r.stdout.splitlines():
            m = re.match(r"(\S+)\s+(\S+)\s+(done|-)\s", ln)
            if m:
                n, g, d = m.groups()
                steps[n] = {"group": g, "phase": GROUP_PHASE.get(g, "other"), "w": max(1.0, EST.get(n, 3)),
                            "state": "skip" if d == "done" else "todo"}
        return steps

    def _run(self, gen):
        try:
            self._run2(gen)
        finally:
            try:
                self.flush_friends()
            except Exception as e:  # noqa: BLE001 - a nicety: never keeps the update lock
                self.add_log("[installer] Invite friends: not written into %s (%s)" % (gameside.MULTI, type(e).__name__))
            if self.mode == "update":
                release_lock(os.path.join(self.dest(), ".installer-ui", "lock"))

    def flush_friends(self):
        """(s292 review L5) the box was saved while this run was writing the launchers and the run then failed or was stopped (the
        done path writes it itself): put the values into the launcher that is there now, so the next installer start (where the
        .bat wins over choices.json) still has them. No launcher = nothing to do (choices.json fills the first one)."""
        with self.lock:
            if not self.multiplayer or not self.friends_pending or self.status in ("running", "verifying"):
                return
            self.friends_pending = False
            fr, bat = dict(self.friends), os.path.join(self.dest(), gameside.MULTI)
            if not os.path.isfile(bat):
                return
            ok, wnote = gameside.set_multi_values(bat, fr["peers"], fr["key"], name=fr.get("name", ""),
                                                  port=fr.get("port", gameside.NET_PORT), detail=True)
            why = wnote if ok else gameside.FRIENDS_NOT_WRITTEN if gameside.multi_lines_there(bat) else gameside.FRIENDS_LATER
        self.add_log("[installer] Invite friends: %s" % (
            ("written into %s%s" % (gameside.MULTI, " (name/port at next install or update)" if why else "")) if ok else why))

    def _sw_phase(self, gen):
        """(s223) first: Savage Wind (swsetup.SW_WANT) with its game code for this release (an older folder upgraded in place; before
        anything else is written, so a failed download leaves the old install as it was). -> False when the run was stopped"""
        with self.lock:
            self.phase_state["sw"] = "run"

        def on_proc(p):
            job_add(self.job, p)
            with self.lock:
                self.proc = p
        try:
            r = swsetup.ensure_ready(self.sw["path"], os.path.join(RELEASE, "bin", "savagewind.exe"), os.path.join(self.dest(), "work"),
                                     log=self.add_log, local_zip=self.stock_zip, on_proc=on_proc, alive=lambda: self._live(gen))
        except swsetup.Fail as e:
            raise RuntimeError(str(e))
        finally:
            with self.lock:
                self.proc = None
        if r == "stopped" or not self._live(gen):
            return False
        with self.lock:
            self.phase_state["sw"] = "done"
            self.set_sw(self.sw["path"])     # it is SW_VERSION now
        return True

    def _run2(self, gen):
        try:
            upd = self.mode == "update"
            if not self._sw_phase(gen):
                return
            gameside.clear_build_id(self.dest())   # (s183) until verify passes again the launchers refuse to start (stale data)
            if upd:   # (s183) the old folder gets this release's program files, then only what changed is rebuilt
                with self.lock:
                    self.phase_state["copy"] = "run"
                self.add_log("[update] %s: %s -> %s" % (self.dest(), self.upd["info"].get("version", "?"), VERSION))
                update.prepare(RELEASE, self.dest(), self.add_log)
                self.save_choices(os.path.join(self.dest(), ".installer-ui", "choices.json"))
            tag = work_tag(RELEASE, self.kit)
            cfgp = self.config()     # (s291) before the drop: an update with another kit asks sorabuild --list for the deps
            drop_other_release_work(os.path.join(self.dest(), "work"), tag, upd, self.add_log,      # (s223: the s221 fix)
                                    kit=self.kit, list_steps=lambda: self._list_steps(cfgp, raw=True),
                                    old_kit_json=os.path.join(self.dest(), update.UPD, "bak", "kit", "kit.json") if upd else None)
            self.add_log("[installer] config %s" % cfgp)
            if upd:
                update.invalidate(self.dest(), self._list_steps(cfgp, raw=True), self.add_log)
                with self.lock:
                    self.phase_state["copy"] = "done"
            steps = self._list_steps(cfgp)
            with self.lock:
                if not self._live(gen):
                    return
                self.steps = steps
                self.phase_state["kh2"] = "run"
            p = self._spawn(gen, [self.kit_python(), "-E", "-P", os.path.join(self.sbdir, "sorabuild.py"), "--config", cfgp, "all"])
            if p is None:
                return

            def build_line(line):
                self.add_log(line)
                self._parse(line)
            rc = self._drain(p, build_line)
            if not self._live(gen):
                return
            if rc:
                raise RuntimeError(self._last_error() or "the build stopped (exit %d)" % rc)
            with self.lock:
                for k in ("kh2", "bakes", "fxrec", "fx", "other"):
                    self.phase_state[k] = "done"
                self.status, self.phase_state["verify"] = "verifying", "run"
            man = os.path.join(self.sbdir, "manifest.thispc.json")
            v = self._spawn(gen, [self.kit_python(), "-E", "-P", os.path.join(self.sbdir, "verify.py"), "--out", self.dest() + "/data",
                                  "--expect", man])
            if v is None:
                return
            out = []

            def verify_line(line):
                out.append(line)
                if not re.match(r"\S+\s+\S+\s+SAME$", line):
                    self.add_log(line)
            rc = self._drain(v, verify_line)
            if not self._live(gen):
                return
            if rc:
                bad = [l for l in out if re.search(r"(DIFF|MISSING|NOT IN)", l)]
                raise RuntimeError(self._after_bad_verify(bad))
            m = [re.match(r"build id (\w+)", l) for l in out]
            with self.lock:
                if not self._live(gen):
                    return
                self.build_id = next((x.group(1) for x in m if x), "")
                self.phase_state["verify"] = "done"
                self.phase_state["game"] = "run"
            # (s177) the game side: bin/ into the install root + the two launchers (safe to repeat; never touches saves)
            with self.lock:     # (s292 mp1b) the box's values as they are now; a Save while the launchers are written is put in after
                fr, fgen = dict(self.friends, now=self.friends_now), self.friends_gen
            if upd:   # bin/ is already this release's (prepare): the game side only checks it + rewrites the launchers
                self.launchers = gameside.install_game_side(self.dest(), self.sw["path"], self.add_log, release=self.dest(), friends=fr)
                update.finish(self.dest(), self.add_log)
                with self.lock:
                    self.set_upd(self.dest())     # it is this version now
            else:
                self.launchers = gameside.install_game_side(self.root, self.sw["path"], self.add_log, friends=fr)
            write_work_for(os.path.join(self.dest(), "work"), tag, "done")
            with self.lock:
                if not self._live(gen):
                    return
                self.phase_state["game"] = "done"
                self.status, self.t1 = "done", time.time()
                # (s292 mp1b) the box was saved while the launchers were written: put its values in now. In the same lock as
                # "game done", so a Save either sees "done" (and writes the launcher itself) or is caught here
                late = None
                if self.friends_gen != fgen and self.launchers.get("multi"):     # (s292 review L4: False, never an exception, on a launcher that cannot be written; s293: none in the single-player download)
                    late = gameside.set_multi_values(self.launchers["multi"], self.friends["peers"], self.friends["key"],
                                                     name=self.friends.get("name", ""), port=self.friends.get("port", gameside.NET_PORT))
                self.friends_pending = False
            self.add_log("[installer] %s in %.1f min, build id %s" % ("updated to %s" % VERSION if upd else "done",
                                                                     (self.t1 - self.t0) / 60, self.build_id))
            if late is False:
                self.add_log("[installer] Invite friends: " + gameside.FRIENDS_NOT_WRITTEN)
        except Exception as e:  # noqa: BLE001 - shown to the player
            with self.lock:
                if not self._live(gen):
                    return
                self.error = str(e)
                self.status, self.t1 = "failed", time.time()
                for k, v in self.phase_state.items():
                    if v == "run":
                        self.phase_state[k] = "failed"
            self.add_log("[installer] FAILED: %s" % e)

    def _after_bad_verify(self, bad):
        """(s178 M2) verify failed: make the next Install rebuild the wrong files instead of skipping every step again. -> the message"""
        msg, self.last_bad = recover_after_bad_verify(self.dest(), bad, getattr(self, "last_bad", None))
        if self.mode == "update":
            msg = update_after_bad_verify(self.dest(), msg)
        self.add_log("[installer] " + msg)
        return msg

    def _last_error(self):
        with self.lock:
            for _, l in reversed(self.log):
                if "FAILED" in l or "[sorabuild]" in l and ("missing" in l or "refuse" in l or "differ" in l or "crash" in l):
                    return l.replace("[sorabuild] ", "")
        return ""

    def _parse(self, line):
        with self.lock:
            if "kh2pick: done" in line or re.match(r"\[sorabuild\] \d+ steps, up to", line):
                self.phase_state["kh2"] = "done"
            m = re.match(r"\[(\w+)\] start$", line)
            if m and m.group(1) in self.steps:
                s = self.steps[m.group(1)]
                s["state"], s["t"] = "run", time.time()
                self.phase_state["kh2"] = "done"
                if self.phase_state[s["phase"]] == "wait":
                    self.phase_state[s["phase"]] = "run"
            m = re.match(r"\[progress\] \d+/\d+ (\w+) ([\d.]+) s", line)
            if m and m.group(1) in self.steps:
                s = self.steps[m.group(1)]
                s["state"], s["secs"] = "done", float(m.group(2))
                ph = s["phase"]
                if all(x["state"] in ("done", "skip") for x in self.steps.values() if x["phase"] == ph):
                    self.phase_state[ph] = "done"
            m = re.match(r"\[sorabuild\] (\w+): done, skipped", line)
            if m and m.group(1) in self.steps:
                self.steps[m.group(1)]["state"] = "skip"

    def cancel(self):
        with self.lock:
            p = self.proc
            if self.status not in ("running", "verifying"):
                return
            self.status, self.t1 = "cancelled", time.time()
            self.resumable = True
        if p:
            if sys.platform == "win32":
                subprocess.run([os.path.join(os.environ.get("SystemRoot", r"C:\Windows"), "System32", "taskkill.exe"), "/T", "/F", "/PID", str(p.pid)], capture_output=True,
                               creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
            else:
                p.kill()
        self.add_log("[installer] stopped. Install again to continue where it stopped.")


# ------------------------------------------------------------------------------------------------ http
def play_solo(st, popen=None):
    """(s185) the Play button: start the solo launcher of the finished install. Returns {} or {"error": plain words}.
    The path is fixed here (nothing from the request). The game is NOT put into the installer's kill-on-close job (only the build
    processes are, via job_add), so it keeps running when the installer window closes."""
    if st.status != "done":
        return {"error": "The install is not finished yet."}
    dest = st.dest()
    bat = os.path.join(dest, gameside.SOLO)
    if not os.path.isfile(bat):
        return {"error": "%s was not found in:\n%s" % (gameside.SOLO, dest)}
    if sys.platform != "win32" and popen is None:
        return {"error": "Starting the game from here only works on Windows."}
    cmd = os.path.join(os.environ.get("SystemRoot", "C:/Windows"), "System32", "cmd.exe")
    try:
        # (s185 review) by its fixed NAME from cwd=dest (".\name": cmd does not always search the current folder), never by full
        # path: cmd /c "<path>" drops the quotes when the path holds & or ^ (an install in "D:\a & b\..."), and then nothing starts
        (popen or subprocess.Popen)([cmd, "/c", ".\\" + gameside.SOLO], cwd=dest, close_fds=True,
                                    creationflags=getattr(subprocess, "CREATE_NEW_CONSOLE", 0) | getattr(subprocess, "CREATE_NEW_PROCESS_GROUP", 0))
    except OSError as e:
        return {"error": "Could not start the game: %s" % e}
    return {}


def add_desktop_shortcut(st):
    """(s185) the done screen's "Add a desktop shortcut": "Legend of Kairi.lnk" on the player's Desktop (resolved by the shell, it may be
    redirected to OneDrive) -> the solo launcher of the finished install. Nothing from the request is used; the folder is fixed here
    (st.desktop_dir exists only for the tests: the page has no way to set it). Returns {"ok": True} or {"error": plain words}."""
    if st.status != "done":
        return {"error": "The install is not finished yet."}
    if sys.platform != "win32" and not getattr(st, "desktop_dir", ""):
        return {"error": "Shortcuts can only be made on Windows."}
    try:
        p = gameside.desktop_shortcut(st.dest(), getattr(st, "desktop_dir", "") or "")
    except RuntimeError as e:
        return {"error": str(e)}
    if hasattr(st, "add_log"):
        st.add_log("[installer] desktop shortcut: %s" % p)
    return {"ok": True}


# (s293 twopkg) the single-player download answers every /api/friends call with this (its page has no Invite friends box)
NO_MULTI = ("This is the single-player download of Legend of Kairi: it has no multiplayer. To play with friends, download the "
            "multiplayer one (its name ends in -multiplayer) and install it over this folder.")


def friends_view(st):
    """(s292 mp1b, neon s304-7) GET /api/friends: what the box shows. The values of the installed Multiplayer launcher when it
    has them (a hand edit counts), else the box's saved ones; this PC's own addresses + Tailscale name (cached 30 s)."""
    if not getattr(st, "multiplayer", False):
        return {"error": NO_MULTI}
    with st.lock:
        dest = st.dest()
        fr = dict(st.friends, now=st.friends_now)
    bat = os.path.join(dest, gameside.MULTI)
    ms = gameside.multi_settings(dest, fr)
    peers, key = ms["peers"], ms["key"]
    t, mine = st.mine_cache
    if mine is None or time.time() - t > 30:
        mine = gameside.my_addresses()
        st.mine_cache = (time.time(), mine)
    def_name = (os.environ.get("USERNAME") or "").strip()[:gameside.NAME_MAX]
    return {"peers": [] if peers == gameside.PLACEHOLDER else [p for p in peers.split(",") if p.strip()], "key": key,
            "name": ms["name"], "default_name": def_name, "port": ms["port"], "default_port": gameside.NET_PORT,
            "port_min": gameside.PORT_MIN, "port_max": gameside.PORT_MAX, "name_max": gameside.NAME_MAX,
            "mine": mine, "launcher": bat if os.path.isfile(bat) else "", "max": gameside.MAX_FRIENDS,
            "key_warn": gameside.KEY_WARN, "key_warn_text": gameside.KEY_WARN_TEXT, "key_min": gameside.KEY_MIN, "key_max": gameside.KEY_MAX, "version": VERSION}


def friends_save(st, body):
    """(s292 mp1b, neon s304-7) POST /api/friends {"text", "key", "name", "port"}: checked, kept in choices.json, and written
    into the installed Multiplayer launcher's lines when there is one (never while the install / update runs: then the game
    step puts it in). -> {"ok", "peers", "key", "name", "port", "written", "later", "note"} or {"error", "field"}."""
    if not getattr(st, "multiplayer", False):     # (s293 twopkg) nothing is kept or written in the single-player download
        return {"error": NO_MULTI}
    text, key = str(body.get("text") or ""), str(body.get("key") or "")
    name_raw = str(body.get("name") or "") if body.get("name") is not None else ""
    port_raw = body.get("port")
    if len(text) > 4000 or len(key) > 400 or len(name_raw) > 128:
        field = "peers" if len(text) > 4000 else ("key" if len(key) > 400 else "name")
        return {"error": "That is too long.", "field": field}
    nm, nbad = gameside.check_name(name_raw)
    if nbad:
        return {"error": nbad, "field": "name"}
    pt, pbad = gameside.check_port(port_raw)
    if pbad:
        return {"error": pbad, "field": "port"}
    with st.lock:
        _, mine = st.mine_cache
    mine_ids = list((mine or {}).get("tailscale", [])) + list((mine or {}).get("lan", []))
    ts_name = (mine or {}).get("ts_name") or ""
    if ts_name:
        mine_ids.append(ts_name)
        short_ts = ts_name.split(".", 1)[0]
        if short_ts and short_ts not in mine_ids:
            mine_ids.append(short_ts)
    peers, bad = gameside.parse_friends(text, mine_ids)
    if bad:
        return {"error": " ".join(bad), "field": "peers", "errors": bad}
    k, kbad = gameside.check_key(key)
    if kbad and (peers or key.strip()):
        return {"error": kbad, "field": "key"}
    with st.lock:
        st.friends = {"peers": ",".join(peers), "key": k if not kbad else "", "name": nm, "port": pt}
        st.friends_now, st.friends_gen = True, st.friends_gen + 1
        busy = st.status in ("running", "verifying") and st.phase_state.get("game") != "done"   # (_run2 writes it then)
        if busy:        # (s292 review L5) and when that run fails / is stopped, flush_friends puts it into the launcher
            st.friends_pending = True
        dest = st.dest()
        fr = dict(st.friends)
    try:
        st.save_choices()
    except OSError:
        pass
    written, note = "", ""
    bat = os.path.join(dest, gameside.MULTI)
    if not busy and os.path.isfile(bat):
        ok, wnote = gameside.set_multi_values(bat, fr["peers"], fr["key"], name=fr["name"], port=fr["port"], detail=True)
        if ok:
            written = bat
            note = wnote
        elif gameside.multi_lines_there(bat):   # (s292 review L4) read-only / open elsewhere: said plainly
            note = gameside.FRIENDS_NOT_WRITTEN
        # (else an older release's launcher without the two lines: "later", the next install / update writes the new one)
    if hasattr(st, "add_log"):     # never the addresses, name, or the key themselves
        st.add_log("[installer] Invite friends: %d address(es), room key %s%s%s" % (
            len(peers), "set" if fr["key"] else "not set",
            ", port %d" % fr["port"] if fr["port"] != gameside.NET_PORT else "",
            (", written into " + gameside.MULTI + (" (name/port at next install or update)" if note else ""))
            if written else ", NOT written into " + gameside.MULTI if note else ""))
    return {"ok": True, "peers": peers, "key": fr["key"], "name": fr["name"], "port": fr["port"],
            "written": written, "later": not written and not note, "note": note, "warn": gameside.key_warning(fr["key"])}


def make_handler(st, token):
    class H(http.server.BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def _send(self, code, body, ctype="application/json"):
            b = body if isinstance(body, bytes) else json.dumps(body).encode()
            self.send_response(code)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(b)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(b)

        def _host_ok(self):
            """(s185 sec) only 127.0.0.1:<port> / localhost:<port> as Host (a DNS-rebinding page gets 403, also for the static files)"""
            port = self.server.server_address[1]
            h = (self.headers.get("Host") or "").strip().lower()
            return h in ("127.0.0.1:%d" % port, "localhost:%d" % port)

        def _tok_ok(self):
            return hmac.compare_digest((self.headers.get("X-Token") or "").encode("utf-8", "replace"), token.encode("utf-8"))

        def do_GET(self):
            if not self._host_ok():
                return self._send(403, {"error": "host"})
            u = urllib.parse.urlparse(self.path)
            if u.path.startswith("/api/"):
                if not self._tok_ok():
                    return self._send(403, {"error": "token"})
                if u.path == "/api/state":
                    q = urllib.parse.parse_qs(u.query)
                    return self._send(200, st.snapshot(int(q.get("since", ["0"])[0])))
                if u.path == "/api/friends":    # (s292 mp1b) the Invite friends box
                    return self._send(200, friends_view(st))
                return self._send(404, {"error": "no such api"})
            if u.path.startswith("/sfx/"):      # s184: only the 4 menu sounds, same token rule as /api/
                if not self._tok_ok():
                    return self._send(403, {"error": "token"})
                nm = u.path[5:]
                if not st.sfx or nm not in uisfx.NAMES:
                    return self._send(404, b"not found", "text/plain")
                try:
                    return self._send(200, open(os.path.join(uisfx.sfx_dir(st.root), nm + ".wav"), "rb").read(), "audio/wav")
                except OSError:
                    return self._send(404, b"not found", "text/plain")
            rel = "index.html" if u.path in ("/", "") else u.path.lstrip("/")
            p = os.path.normpath(os.path.join(UI, rel))
            if os.path.commonpath([p, UI]) != UI or not os.path.isfile(p):
                return self._send(404, b"not found", "text/plain")
            ctype = mimetypes.guess_type(p)[0] or "application/octet-stream"
            if p.endswith(".js"):
                ctype = "text/javascript"
            self._send(200, open(p, "rb").read(), ctype)

        def do_POST(self):
            if not self._host_ok():
                return self._send(403, {"error": "host"})
            if not self._tok_ok():
                return self._send(403, {"error": "token"})
            n = int(self.headers.get("Content-Length") or 0)
            try:
                body = json.loads(self.rfile.read(n) or b"{}")
            except ValueError:
                body = {}
            u = urllib.parse.urlparse(self.path).path
            if u == "/api/pick":
                what = body.get("what")
                cur = {"sw": st.sw, "kh2": st.kh2, "upd": st.upd}.get(what, st.kh2)["path"]
                if what == "upd" and not cur:
                    cur = os.path.dirname(st.root)       # an older release usually sits next to this one
                if not st.pick_lock.acquire(blocking=False):
                    return self._send(200, {"picked": ""})     # a picker is already open
                try:
                    p = pick_folder("Choose your Savage Wind %s folder" % SW_VERSION if what == "sw" else
                                    "Choose the folder of your older Legend of Kairi" if what == "upd" else
                                    "Choose your KINGDOM HEARTS HD 1.5+2.5 ReMIX folder", cur)
                except OSError as e:
                    return self._send(200, {"error": str(e)})
                finally:
                    st.pick_lock.release()
                if p:
                    with st.lock:
                        if st.status in ("running", "verifying"):
                            return self._send(200, {"error": "the install is running"})
                        if what == "sw":
                            st.set_sw(p)
                        elif what == "upd":
                            st.set_upd(p)
                        else:
                            st.set_kh2(p)
                    st.save_choices()
                return self._send(200, {"picked": p})
            if u == "/api/update":      # (s183) set (path) or clear ("") the old install to update without the picker (also: tests)
                with st.lock:
                    if st.status in ("running", "verifying"):
                        return self._send(200, {"error": "the install is running"})
                    st.set_upd(body.get("path") or "")
                    st.mode = "install"
                return self._send(200, {"ok": st.upd["ok"], "msg": st.upd["msg"]})
            if u == "/api/install":
                return self._send(200, {"error": st.start()})
            if u == "/api/cancel":
                st.cancel()
                return self._send(200, {})
            if u == "/api/open":
                what = body.get("what")
                p = {"log": os.path.join(st.dest(), "work", "logs"), "root": st.dest(),
                     "licenses": os.path.join(st.root, "LICENSES")}.get(what)
                if what == "licenses" and not os.path.isdir(p):   # (s185) dev tree / a zip without the copy: the kit has them
                    p = os.path.join(st.kit, "LICENSES")
                if what == "log" and not os.path.isdir(p):        # no logs yet (nothing ran): the install folder
                    p = st.dest()
                if not p or not os.path.exists(p):
                    return self._send(200, {"error": "That folder does not exist yet:\n%s" % (p or what)})
                if sys.platform == "win32":
                    os.startfile(os.path.normpath(p))  # noqa: S606 - opens one of our own folders in Explorer
                return self._send(200, {})
            if u == "/api/play":        # (s185) fixed path, only after a finished install; no request field is used
                return self._send(200, play_solo(st))
            if u == "/api/shortcut":    # (s185) the same rules: only when done, fixed paths, no request field is used
                return self._send(200, add_desktop_shortcut(st))
            if u == "/api/friends":     # (s292 mp1b) the Invite friends box: checked here, written only into the fixed launcher path
                return self._send(200, friends_save(st, body if isinstance(body, dict) else {}))
            if u == "/api/friends/key":
                return self._send(200, {"error": NO_MULTI} if not st.multiplayer else {"key": gameside.make_room_key()})
            return self._send(404, {"error": "no such api"})
    return H


class Server(socketserver.ThreadingMixIn, http.server.HTTPServer):
    daemon_threads = True


def find_edge():
    for base in (os.environ.get("ProgramFiles(x86)"), os.environ.get("ProgramFiles"), os.environ.get("LOCALAPPDATA")):
        if base:
            p = os.path.join(base, "Microsoft", "Edge", "Application", "msedge.exe")
            if os.path.isfile(p):
                return p
    return ""


def pid_alive(pid):
    if pid <= 0:
        return False
    if sys.platform != "win32":
        try:
            os.kill(pid, 0)
            return True
        except OSError:
            return False
    import ctypes
    k = ctypes.WinDLL("kernel32", use_last_error=True)   # (s183) the real last error, not one Python's own calls left behind
    k.OpenProcess.restype = ctypes.c_void_p
    h = k.OpenProcess(0x1000, False, pid)         # PROCESS_QUERY_LIMITED_INFORMATION
    if not h:
        return ctypes.get_last_error() == 5       # access denied = it exists
    code = ctypes.c_ulong()
    ok = k.GetExitCodeProcess(ctypes.c_void_p(h), ctypes.byref(code))
    k.CloseHandle(ctypes.c_void_p(h))
    return bool(ok) and code.value == 259         # STILL_ACTIVE


def _not_python(pid):
    """(s183) True when pid is a running program that is NOT a python (the lock's installer is gone and Windows gave its number to
    another program); False when it is a python or cannot be told"""
    if sys.platform != "win32":
        return False
    import ctypes
    from ctypes import wintypes
    k = ctypes.WinDLL("kernel32", use_last_error=True)
    k.OpenProcess.restype = wintypes.HANDLE
    h = k.OpenProcess(0x1000, False, pid)
    if not h:
        return False
    try:
        buf, n = ctypes.create_unicode_buffer(1024), wintypes.DWORD(1024)
        if not k.QueryFullProcessImageNameW(wintypes.HANDLE(h), 0, buf, ctypes.byref(n)):
            return False
        return not os.path.basename(buf.value).lower().startswith("python")
    finally:
        k.CloseHandle(wintypes.HANDLE(h))


def _lock_live(pid, lp):
    """(s257) True when the installer that wrote lock file lp (its pid) still runs. It does NOT when: there is no such process; this
    account may not even ask about the process (our installer runs as this account, so that is a Windows service that got the dead
    installer's number after a restart: the s256 update a shutdown cut off answered 'another installer is already running' for
    good); the program is not a python (s183); the process started AFTER the lock was written (the number was given out again)."""
    if pid <= 0:
        return False
    if sys.platform != "win32":
        return pid_alive(pid)
    import ctypes
    from ctypes import wintypes
    k = ctypes.WinDLL("kernel32", use_last_error=True)
    k.OpenProcess.restype = wintypes.HANDLE
    h = k.OpenProcess(0x1000, False, pid)                 # PROCESS_QUERY_LIMITED_INFORMATION
    if not h:
        return False
    h = wintypes.HANDLE(h)
    try:
        code = wintypes.DWORD()
        if not k.GetExitCodeProcess(h, ctypes.byref(code)) or code.value != 259:      # STILL_ACTIVE
            return False
        buf, n = ctypes.create_unicode_buffer(1024), wintypes.DWORD(1024)
        if k.QueryFullProcessImageNameW(h, 0, buf, ctypes.byref(n)) and not os.path.basename(buf.value).lower().startswith("python"):
            return False
        ft = [wintypes.FILETIME() for _ in range(4)]
        if k.GetProcessTimes(h, *[ctypes.byref(f) for f in ft]):
            born = (ft[0].dwHighDateTime << 32) | ft[0].dwLowDateTime
            try:
                written = os.stat(lp).st_mtime_ns // 100 + 116444736000000000        # file time: 100 ns units since 1601
            except OSError:
                return True
            if born > written + 50000000:                 # 5 s of slack: a FAT drive keeps file times to 2 s only
                return False
        return True
    finally:
        k.CloseHandle(h)


def acquire_lock(root):
    """(s178 S2) one installer per folder: <root>/.installer-ui/lock holds our pid (created exclusively; the file stays the pid alone,
    selfupdate.py of every release reads it). A lock whose process is gone (crash, power loss) is replaced. -> True if we hold it
    now, False if another live installer does."""
    d = os.path.join(root, ".installer-ui")
    os.makedirs(d, exist_ok=True)
    lp = os.path.join(d, "lock")
    for _ in range(3):
        try:
            fd = os.open(lp, os.O_CREAT | os.O_EXCL | os.O_WRONLY)
        except FileExistsError:
            try:
                pid = int(open(lp).read().strip() or 0)
            except (OSError, ValueError):
                pid = 0
            if pid and pid != os.getpid() and _lock_live(pid, lp):
                return False
            try:
                os.remove(lp)
            except OSError:
                pass
            continue
        os.write(fd, str(os.getpid()).encode())
        os.close(fd)
        import atexit
        atexit.register(release_lock, lp)
        return True
    return False


def release_lock(lp):
    try:
        if int(open(lp).read().strip() or 0) == os.getpid():
            os.remove(lp)
    except (OSError, ValueError):
        pass


def front_window():
    if sys.platform == "win32":
        import ctypes
        h = ctypes.windll.user32.FindWindowW(None, WINDOW_TITLE)
        if h:
            ctypes.windll.user32.ShowWindow(h, 9)
            ctypes.windll.user32.SetForegroundWindow(h)


def message_box(text):
    print(text, flush=True)
    if sys.platform == "win32":
        import ctypes
        ctypes.windll.user32.MessageBoxW(None, text, WINDOW_TITLE, 0x10)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=os.path.normpath(os.path.join(HERE, "..", "..")))
    ap.add_argument("--kit")
    ap.add_argument("--kh2img", help="dev: an Image/dt (or Epic Image/en) to read instead of the chosen KH2 folder's (e.g. unmodded hard links)")
    ap.add_argument("--port", type=int, default=0)
    ap.add_argument("--browser", action="store_true", help="dev: open in the default browser, serve until Ctrl+C")
    ap.add_argument("--serve", action="store_true", help="dev: only serve (print the URL), until Ctrl+C")
    ap.add_argument("--update", help="(s184, Update.bat) the older install to update: picked already, the player presses Update")
    ap.add_argument("--stock-zip", help="(s223) dev / tests: a local copy of the stock Savage Wind zip (swsetup.STOCK) instead of the download (its sha256 is still checked)")
    a = ap.parse_args()
    wine = setupguard.wine_version()
    if wine:   # (s288 K8) the Windows package under Proton / Wine (Steam Deck): its game code build fails there
        print("installer: Wine %s" % wine, flush=True)
        message_box(setupguard.WINE_TEXT)
        return 1
    root = os.path.abspath(a.root)
    if not root.isascii():   # (s178 S6) the mod and the build tools open files by their ANSI name
        message_box("The folder this is in has letters in its name that Windows programs here cannot handle:\n\n%s\n\n"
                    "Move the whole Legend of Kairi folder to a path with plain letters only, for example C:\\Games\\Legend of Kairi, "
                    "and start the installer from there." % root)
        return 1
    if not acquire_lock(root):
        front_window()
        print("installer: another installer is already running on this folder", flush=True)
        return 0
    st = State(a)
    if a.update:
        st.set_upd(a.update)
        st.add_log("[installer] Update.bat: updating %s" % st.upd["path"] if st.upd["ok"] else "[installer] Update.bat: %s" % st.upd["msg"])
    token = secrets.token_urlsafe(18)
    srv = Server(("127.0.0.1", a.port), make_handler(st, token))
    url = "http://127.0.0.1:%d/?t=%s" % (srv.server_address[1], token)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    print("installer: %s (root %s)" % (url, st.root), flush=True)
    shown = False
    if not (a.browser or a.serve):
        shown = show_window(st, url)
    if not shown:
        if not a.serve:
            import webbrowser
            webbrowser.open(url)
        try:
            while True:
                time.sleep(3600)
        except KeyboardInterrupt:
            pass
    st.cancel()
    srv.shutdown()


def show_window(st, url):
    """our own window (kit tools/installer_host = WebView2, no browser / account / extensions); on a PC without the WebView2
    runtime: a locked-down Edge app window (InPrivate = no sign-in or sync, extensions off). Returns after the window closed;
    False if neither could be shown."""
    host = os.path.join(st.kit, "tools", "installer_host", "LegendOfKairiSetup.exe")
    if os.path.isfile(host):
        env = dict(os.environ, DOTNET_ROOT=os.path.join(st.kit, "dotnet"))
        t = time.time()
        rc = subprocess.run([host, "--url", url, "--data", os.path.join(st.root, ".installer-ui", "webview"), "--title", WINDOW_TITLE],
                            env=env).returncode
        if rc != 3:   # 3 = no WebView2 runtime
            if rc and time.time() - t < 5:
                st.add_log("[installer] window program failed (%d), trying Edge" % rc)
            else:
                return True
    edge = find_edge()
    if not edge:
        return False
    prof = os.path.join(st.root, ".installer-ui", "edge")
    subprocess.run([edge, "--app=" + url, "--user-data-dir=" + prof, "--inprivate", "--disable-extensions", "--disable-sync",
                    "--no-first-run", "--no-default-browser-check", "--window-size=1280,760", "--disable-features=Translate",
                    "--hide-crash-restore-bubble", "--disable-background-networking", "--disable-default-apps"])
    return True


if __name__ == "__main__":
    sys.exit(main())
