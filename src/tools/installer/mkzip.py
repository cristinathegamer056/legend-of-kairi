"""mkzip: make the friend release folder + zip of "Legend of Kairi" (s177) - dev PC only, friends never run this.

  python -E -P tools/installer/mkzip.py --kit <mkkit output> --out <empty release dir> [--zip <file.zip>]
      [--exe build/savagewind.exe] [--dll build/sora_mod.dll] --src-commit "exe=42a9182 dll=96ec63d"
      [--runtime-dlls <Savage Wind folder with SDL3.dll, avcodec-63.dll ...>] [--no-runtime-dlls] [--version 0.1.0-alpha]
      --track github|melty      (s223, required) github = the public GitHub release: single player (SAVAGEWIND_SORA_SOLO=1 in
                                bin/kairi_env.txt), the DLL built with NO_MELTY=1, and meltycheck refuses anything of Melty's;
                                melty = the Melty package's zip (as before)
      [--multiplayer]           (s293 twopkg, github only) the MULTIPLAYER download (pkgkind.py): manifest.json "multiplayer": true,
                                the DLL must carry the UDP room (udpnet_markers kind udp), the zip is Legend-of-Kairi-<v>-multiplayer.zip.
                                Without it (github): the SINGLE-PLAYER download, the DLL must be a NO_UDPNET=1 one (kind none:
                                no WS2_32 import, no room strings); manifest.json has no "multiplayer" key (as 0.2.x)

Release folder (= what the friend unpacks; the installer's --root defaults to this folder):
  Install Legend of Kairi.cmd     starts the installer with the kit's own python
  kit/                            mkkit output (python, .NET runtime, tools, installer window, LICENSES)
  tools/sorabuild, tools/installer  the git-tracked files of this checkout (no dev config, no mkzip)
  LICENSES/                       copy of kit/LICENSES (the credits page opens this one)
  bin/                            savagewind.exe + sora_mod.dll (+ the runtime DLLs the exe imports, + (s212) the fonts and the
                                  pipeline seed it looks for beside itself, + kairi_env.txt: SAVAGEWIND_SORA=1)
  manifest.json                   release, data build id, bin file sha256s, the source commit of exe + DLL
Nothing from BotW / KH2 / saves / logs goes in: the installer builds the mod data on the friend's PC.
"""
import argparse
import fnmatch
import hashlib
import json
import os
import shutil
import subprocess
import sys
import time
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import meltycheck  # noqa: E402  (s223: nothing of Melty's in the GitHub release)
import gameside    # noqa: E402  (s254: its SW_WANT must be swsetup's)
import swsetup     # noqa: E402  (s254: the Savage Wind version + game code ids this release is for)
sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "sorabuild"))
import sb          # noqa: E402  (s291: sb.kit_stale, the same kit source check a player's build makes at cs_build)
import optin       # noqa: E402  (s292 melty26: --optin, an opt-in sorabuild step ON in this package only)
import pkgkind     # noqa: E402  (s293 twopkg: the single-player / multiplayer download names + manifest key)
import udpnet_markers  # noqa: E402  (s293 twopkg: the DLL of each download: no UDP net / the UDP room)

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))
NAME = "Legend of Kairi"
DEFAULT_EXE = "D:/SoraBotW/src/sw-a41/build/savagewind.exe"
DEFAULT_DLL = "D:/SoraBotW/src/sw-a41/build/sora_mod.dll"
# DLLs the exe imports that are not Windows system DLLs (objdump -p, s177). The mod DLL imports only Windows DLLs + savagewind.exe.
# (s187) + what THOSE DLLs import: SDL3.dll imports libiconv-2.dll, which 0.1.0-0.1.4 did not ship (it only worked because the
# launcher's working folder is the stock Savage Wind folder, which has it). main() now follows the imports of every shipped DLL.
RUNTIME_DLLS = ["SDL3.dll", "avcodec-63.dll", "avformat-63.dll", "avutil-61.dll", "swscale-10.dll", "libshaderc_shared.dll",
                "libgcc_s_seh-1.dll", "libstdc++-6.dll", "libwinpthread-1.dll", "libiconv-2.dll"]
SYSTEM_DLLS = {"kernel32.dll", "user32.dll", "shell32.dll", "winmm.dll", "ws2_32.dll", "pdh.dll", "vulkan-1.dll",
               "advapi32.dll",  # (s212: Savage Wind 0.5.3's exe imports ADVAPI32 too, as stock 0.5.3-alpha.5's does)
               "gdi32.dll", "winhttp.dll"}  # (s250: Savage Wind 0.6.0's exe imports GDI32 + WINHTTP too, objdump -p of our build)
# (s187) Windows DLLs the RUNTIME DLLs import (never shipped). Checked with objdump -p on the stock 0.4.1-alpha.4 DLLs (s212: stock
# 0.5.3-alpha.5 ships the very same DLL files, sha256 equal; s250: so does stock 0.6.0-alpha.6, all ten cmp-equal to 0.5.3's).
SYSTEM_DLLS_RT = {"advapi32.dll", "gdi32.dll", "imm32.dll", "ole32.dll", "oleaut32.dll", "setupapi.dll", "version.dll", "bcrypt.dll",
                  "secur32.dll", "crypt32.dll", "ncrypt.dll", "msvcrt.dll", "ucrtbase.dll", "ntdll.dll", "iphlpapi.dll", "dbghelp.dll",
                  "dwmapi.dll", "uxtheme.dll", "shlwapi.dll", "comctl32.dll", "hid.dll", "cfgmgr32.dll", "rpcrt4.dll", "psapi.dll",
                  "userenv.dll", "avrt.dll", "mfplat.dll", "mf.dll", "mfreadwrite.dll", "evr.dll", "propsys.dll", "d3d11.dll",
                  "d3d12.dll", "dxgi.dll", "dxva2.dll", "d3d9.dll", "winhttp.dll", "wldap32.dll", "comdlg32.dll", "powrprof.dll"}
# (s187) LICENSES/bin-runtime-DLLs.txt: what bin/ ships besides our own exe + DLL
BIN_LICENSE_NOTE = """Legend of Kairi - the runtime DLLs in bin/
==========================================

bin/savagewind.exe and bin/sora_mod.dll are built from Savage Wind (MIT, SavageWind-MIT.txt) plus this mod. The other DLLs in
bin/ are the unchanged runtime libraries from the Savage Wind 0.6.0-alpha.6 Windows release:

File(s)                                              Library                      License
---------------------------------------------------  ---------------------------  -------------------------------------------
SDL3.dll                                             SDL 3                        zlib license (https://libsdl.org)
libiconv-2.dll                                       GNU libiconv (used by SDL3)  LGPL-2.1-or-later (LGPL-2.1.txt)
avcodec-63.dll avformat-63.dll avutil-61.dll         FFmpeg libraries             LGPL-2.1-or-later (LGPL-2.1.txt)
  swscale-10.dll
libshaderc_shared.dll                                Shaderc (Google)             Apache-2.0
libgcc_s_seh-1.dll libstdc++-6.dll                   GCC runtime libraries        GPL-3.0 with the GCC Runtime Library Exception
libwinpthread-1.dll                                  mingw-w64 winpthreads        MIT / BSD-3-Clause

Also from that release, unchanged, because savagewind.exe looks for them beside itself:
FiraSans-Medium.ttf FiraSans-SemiBold.ttf            Fira Sans (menus, labels)    SIL Open Font License 1.1 (FiraSans-OFL.txt)
NotoSansThai-Medium.ttf                              Noto Sans Thai               SIL Open Font License 1.1 (NotoSansThai-OFL.txt)
NotoSansHebrew-Medium.ttf                            Noto Sans Hebrew             SIL Open Font License 1.1 (NotoSansHebrew-OFL.txt)
vk_pipelines.seed                                    Savage Wind's pipeline seed  MIT (SavageWind-MIT.txt; hashes and render state,
                                                                                  nothing of the game)
amd_fidelityfx_loader_vk.dll                         AMD FSR API (FSR 3 / FSR 4)  AMD's binary licence, redistribution allowed with its
  amd_fidelityfx_upscaler_vk.dll                                                  notice (AMD-FidelityFX-DLL-LICENSE.txt, beside them
                                                                                  and in LICENSES/). Loaded only when present; they need
                                                                                  the Microsoft Visual C++ runtime, as in stock.
The OFL texts are next to the fonts in bin/ and in LICENSES/. bin/kairi_env.txt is ours (SAVAGEWIND_SORA=1: the mod on, Savage
Wind's update check and installs off, also when bin/savagewind.exe is started by hand).

Source code: https://www.gnu.org/software/libiconv/ , https://ffmpeg.org/download.html , https://github.com/libsdl-org/SDL ,
https://github.com/google/shaderc , https://gcc.gnu.org , https://www.mingw-w64.org . You may replace any of these DLLs with
your own build of the same library version.
"""
# (s212) what savagewind.exe looks for beside itself (runtime/paths.c rt_resource: the exe's folder first) and stock ships there:
# the fonts (menus, button labels, Thai / Hebrew menus) with their licenses, and the pipeline seed (precompile.c seed_find).
# From the --runtime-dlls folder (the stock release), unchanged.
STOCK_RESOURCES = ["FiraSans-Medium.ttf", "FiraSans-SemiBold.ttf", "FiraSans-OFL.txt", "NotoSansThai-Medium.ttf", "NotoSansThai-OFL.txt",
                   "NotoSansHebrew-Medium.ttf", "NotoSansHebrew-OFL.txt", "vk_pipelines.seed",
                   # (s250, Savage Wind 0.6.0) AMD's FSR API: fsr_api.cpp loads amd_fidelityfx_loader_vk.dll from the exe's folder
                   # (stock ships both + AMD's licence there; the bigger 0.6.0 vk_pipelines.seed comes from the same folder)
                   "amd_fidelityfx_loader_vk.dll", "amd_fidelityfx_upscaler_vk.dll", "AMD-FidelityFX-DLL-LICENSE.txt"]
COLOUR_LUTS = ["Dormant.cube", "Ember.cube", "Savage_Wind.cube", "README.md"]   # (s227) stock's colour-luts/ folder, CC0
# (s212) license texts of stock files that the kit's LICENSES/ lacks (FidelityFX: the FSR 1 code built into savagewind.exe)
STOCK_LICENSES = ["NotoSansThai-OFL.txt", "NotoSansHebrew-OFL.txt", "FidelityFX-LICENSE.txt", "AMD-FidelityFX-DLL-LICENSE.txt"]
# (s212, review R1) bin/kairi_env.txt (runtime/kairi_env.h, read first in main): a plain start of bin/savagewind.exe is the mod with
# Savage Wind's updater off (post_update.c update_off_for_mod). The real environment wins, so the launchers can still say otherwise.
# (s293 polish1, GLITCHES line 152 TODO) + the vertex-copy feature off, as every launcher sets it (gameside.py, kairi.sh, Melty's
# play.py: s219 / s227, 14 fps less after a death / load): a plain start of bin/savagewind.exe had it on (exec.c vdyn_on: unset = 1).
KAIRI_ENV = ("# Legend of Kairi: read by savagewind.exe at start (runtime/kairi_env.h). Unset variables only; the environment wins.\n"
             "SAVAGEWIND_SORA=1\n"
             "SAVAGEWIND_VK_VDYN=0\n")
# (s223) the GitHub release plays on your own: a plain start of bin/savagewind.exe never turns the mod's co-op on either
KAIRI_ENV_GITHUB = KAIRI_ENV + "SAVAGEWIND_SORA_SOLO=1\n"
# (s212, review R1) Savage Wind's updater files: with sw-manifest.txt beside the exe the stock update check, the Configuration detour
# and SW Update (which would put the STOCK savagewind.exe over ours) come back. Never in a release, anywhere.
FORBIDDEN = {"sw-manifest.txt", "sw update.exe", "savage wind configuration.exe",
             # (s250, Savage Wind 0.6.0) RecompLauncher's setup file (it would set the folder up as STOCK Savage Wind), and NVIDIA's
             # DLSS library + its licence (never ours to ship: the stock setup downloads it on an NVIDIA PC, dlss_fetch.c)
             "recomplauncher.json", "nvngx_dlss.dll", "nvidia-dlss-license.txt"}
SKIP_TOOLS = {"tools/installer/mkzip.py", "tools/sorabuild/config.thispc.json", "tools/sorabuild/config.fxrec.json",
              # host tests and the dev-only PHH-oracle proof scripts (they name C:/Users/... paths; the build steps never call them)
              "tools/installer/test_gameside.py", "tools/installer/test_recover.py", "tools/installer/test_lock.py",
              "tools/installer/test_update.py", "tools/installer/test_precheck.py", "tools/installer/test_selfupdate.py", "tools/installer/test_uisfx.py",
              "tools/installer/test_shortcut.py", "tools/installer/test_play.py", "tools/installer/test_server.py", "tools/installer/signrel.py",
              "tools/installer/test_swsetup.py", "tools/installer/test_swinstall.py", "tools/installer/test_luts.py", "tools/installer/meltycheck.py",
              "tools/installer/test_meltycheck.py", "tools/installer/build_github_dll.sh", "tools/sorabuild/kit/rebuild_tools.py",   # (s223)
              "tools/installer/test_amdclean.py",   # (s241)
              "tools/installer/test_kitdrop.py",    # (s291) host test of kitdrop.py
              "tools/installer/README_MULTIPLAYER_SECTION.md",   # (s292) text for the public README, not a release file
              "tools/installer/test_friends.py",    # (s292) host test of the Invite friends box
              "tools/installer/udpnet_markers.py", "tools/installer/test_twopkg.py",   # (s293 twopkg) dev checks + their host test
              "tools/sorabuild/test_optin.py",      # (s292 melty26) host test of optin.py (mkzip --optin)
              "tools/sorabuild/test_ours_pins.py", "tools/sorabuild/ours_pins.json",   # (s310 campfix) ours/ -> manifest drift guard
              "tools/sorabuild/nethorse/horse_install.py",   # (neon s304-15) dev/lab hand-installer; steps/nethorse.py calls horse_bake.py directly
              "tools/sorabuild/test_pesig.py",   # (s201) host test of pesig.py (reads the dev kit + Melty's signed copy)
              "tools/sorabuild/logo/dev/gen_layers.py", "tools/sorabuild/logo/dev/README.md",
              "tools/sorabuild/ragmap/dev/dump_old.c", "tools/sorabuild/ragmap/dev/dump_new.c", "tools/sorabuild/ragmap/dev/proof.sh",
              # (s182) the old frozen sound recipe (made from PHH's mined tables; step sounds_mine mines it at install now), its retired
              # generator and the dev compare tool
              "tools/sorabuild/sounds/dev/recipe_reference.json", "tools/sorabuild/sounds/dev/gen_recipe.py",
              "tools/sorabuild/sounds/mine/cmp_part.py",
              "tools/sorabuild/fxrec/cmpfile.sh", "tools/sorabuild/fxrec/phf2proof.py", "tools/sorabuild/fxrec/phf2rawcmp.py"}
# (s182) loopend.py + phf2write.py were skipped in s179 but recordall.py RUNS them (fxrec_build crashed at a friend install): they ship
# (s178 S9) must never be in a release. Dirs/files by name anywhere, dirs only at the top level (the kit's python has its own data/ dirs)
BAD_ANY = {"__pycache__", "save", "saves", "extracted", "romfs", ".git", ".installer-ui", ".env"}
BAD_TOP = {"work", "data", "logs", "play", "recon"}
BAD_GLOB = ["*.log", "*.sav", "*.pyc", "*.key", "*.pem", "config.*.json", "live_test.txt", "sora_mod_live*", "Play Legend of Kairi*.bat",
            "*.lnk"]    # (s185) shortcuts are made on the player's PC (they hold absolute paths of the PC they were made on)
KEEP_PEM = ("cacert.pem",)       # the kit's python (certifi) ships its CA list
TEXT_EXT = {".py", ".json", ".txt", ".md", ".cmd", ".bat", ".cs", ".c", ".h", ".js", ".html", ".css", ".csproj", ".ps1", ".sh", ".ini",
            ".cfg", ".xml", ".toml"}
USER_PATH = ("c:/users/", "c:" + chr(92) + "users" + chr(92))


def sha256(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 22), b""):
            h.update(b)
    return h.hexdigest()


def tracked(rel):
    out = subprocess.run(["git", "-C", REPO, "ls-files", "-z", rel], capture_output=True, check=True).stdout
    return [p for p in out.decode("utf-8").split("\0") if p]


def imports(exe):
    """the DLL names a PE file imports (objdump -p, from the MSYS2 ucrt64 binutils on PATH)"""
    out = subprocess.run(["objdump", "-p", exe], capture_output=True, text=True, check=True).stdout
    return sorted({ln.split(":", 1)[1].strip() for ln in out.splitlines() if ln.strip().startswith("DLL Name:")})


def dll_misses(exe, dll, dump=None):
    """(s255, the s254 review's finding 6) the names sora_mod.dll takes from savagewind.exe that this exe does not export
    ([] = the pair fits). The DLL links the exe's exports by name: one built against another exe build's import library
    would not load on a player's PC. objdump -p of both (dump: tests)."""
    dump = dump or (lambda p: subprocess.run(["objdump", "-p", p], capture_output=True, text=True, check=True).stdout)
    want, on = set(), False
    for ln in dump(dll).splitlines():
        s = ln.strip()
        if s.startswith("DLL Name:"):
            on = s.split(":", 1)[1].strip().lower() == "savagewind.exe"
        elif on:
            parts = s.split()       # "<vma>  <ordinal | <none>>  <hint>  <name>"
            if len(parts) >= 4 and len(parts[0]) >= 8 and all(c in "0123456789abcdef" for c in parts[0]):
                want.add(parts[3])
            elif not s:
                on = False
    have, on = set(), False
    for ln in dump(exe).splitlines():
        s = ln.strip()
        if s.startswith("[Ordinal/Name Pointer] Table"):
            on = True
        elif on and s.startswith("["):
            have.add(s.rsplit(None, 1)[-1])     # "[   0] +base[   1]  0000 <name>"
        elif on and s and not s.startswith("Ordinal"):
            on = False
    if not want:
        return ["(objdump shows no import from savagewind.exe in %s)" % dll]
    return sorted(want - have)


def forbidden_files(out):
    """(s212, review R1) Savage Wind's updater files anywhere in the release folder (by name, any case) -> their paths"""
    return [os.path.relpath(os.path.join(d, n), out) + "  (Savage Wind's updater / RecompLauncher / DLSS file: never in a release)"
            for d, dirs, fs in os.walk(out) for n in dirs + fs if n.lower() in FORBIDDEN]


def kit_mismatch(kit):
    """(s291, the s291 review's finding 1) the kit's tools must be built from THIS tree's sources (sb.kit_stale, the very check
    sb.kit_tool makes on the player's PC): a zip with a stale kit packs fine and then stops at cs_build on every PC"""
    try:
        kj = json.load(open(os.path.join(kit, "kit.json"), encoding="utf-8"))
    except (OSError, ValueError) as e:
        return ["%s/kit.json cannot be read (%s)" % (kit, e)]
    stale = sb.kit_stale(kj)
    src = kj.get("src") if isinstance(kj, dict) and isinstance(kj.get("src"), dict) else {}
    if stale:
        return ["kit tool %s was built from other sources (kit %s, tree %s)" % (
            t, str(src.get(t) or "none")[:12], sb.src_hash(t)[:12]) for t in stale]
    return []


def version_mismatch(exe, stock_dir):
    """(s254, the s252 review's finding 4) -> the reasons this package would not fit ONE Savage Wind version ([] = fine): the
    installer (swsetup.SW_WANT + its pinned stock zip), the launcher's check (gameside.SW_WANT), the stock folder the runtime
    files come from (its sw-manifest.txt), the licence note, and the game code ids the exe carries (swsetup.GAME_IDS: what
    stock's setup builds on a player's PC). s250's package had 0.6.0 files with a 0.5.3 installer."""
    want = swsetup.SW_WANT
    bad = []
    if gameside.SW_WANT != want:
        bad.append("gameside.SW_WANT is %s, swsetup.SW_WANT is %s" % (gameside.SW_WANT, want))
    if want not in swsetup.STOCK["name"] or ("/v%s/" % want) not in swsetup.STOCK["url"]:
        bad.append("swsetup.STOCK (%s) is not the Savage Wind %s zip" % (swsetup.STOCK["name"], want))
    have = swsetup.manifest_version(stock_dir)
    if have != want:
        bad.append("--runtime-dlls %s has Savage Wind %s, the installer is for %s" % (stock_dir, have or "(no sw-manifest.txt)", want))
    if ("Savage Wind %s Windows release" % want) not in BIN_LICENSE_NOTE:
        bad.append("BIN_LICENSE_NOTE does not name the Savage Wind %s Windows release" % want)
    lacks = [g for g in swsetup.GAME_IDS if not swsetup.exe_has_id(exe, g)]
    if lacks:
        bad.append("%s does not carry the game code id(s) %s of stock Savage Wind %s (built from another Savage Wind version, or "
                   "from a tree whose game code sources changed)" % (exe, ", ".join(lacks), want))
    return bad


def kind_mismatch(track, multi, dll, version, zip_path=None, kind=None):
    """(s293 twopkg) -> the reasons this DLL / zip name do not fit the download ([] = fine). github single player = the DLL of
    make NO_MELTY=1 NO_UDPNET=1 (build_github_dll.sh ... solo: build-solo/), no WS2_32 import and no UDP room strings;
    github multiplayer (--multiplayer) = build-nomelty/ (the UDP room). The zip name is the one Update.bat looks for
    (pkgkind.win_asset). Melty's track: not checked (its DLL has Melty's rooms). kind: tests (udpnet_markers.kind)"""
    if track != "github":
        return []
    bad = []
    want = "udp" if multi else "none"
    got = (kind or udpnet_markers.kind)(dll)
    if got != want:
        bad.append("%s is %s, but this is the %s download (%s). Single player = the DLL of make NO_MELTY=1 NO_UDPNET=1 "
                   "(build_github_dll.sh ... solo: build-solo/), multiplayer = build-nomelty/ with --multiplayer" % (
                       dll, "a multiplayer DLL" if got == "udp" else "a DLL without UDP net" if got == "none" else got,
                       pkgkind.label(multi), "--multiplayer" if multi else "no --multiplayer"))
    if zip_path and os.path.basename(zip_path) != pkgkind.win_asset(version, multi):
        bad.append("--zip %s: the %s download of %s is named %s (Update.bat looks for that name)" % (
            os.path.basename(zip_path), pkgkind.label(multi), version, pkgkind.win_asset(version, multi)))
    return bad


MELTY_OPTIN = ("nethorse",)  # (s307 q9) the opt-in steps every Melty zip turns ON (its DLL has Melty's co-op rooms + nethorse ON)


def track_optin(track, opts, no_optin=False):
    """(s307 q9) -> the opt-in keys this package stages. The Melty track adds MELTY_OPTIN (Melty 0.2.6 must-fix: nethorse is ON
    in the DLL but a plain `mkzip --track melty` built no horse data on the player's PC); --no-optin = none at all (an old
    single-player Melty layout). GitHub: only the --optin keys given, as before (its single-player zip stays byte-identical)."""
    if no_optin:
        if opts:
            raise SystemExit("mkzip: --no-optin and --optin %s together" % ",".join(opts))
        return []
    keys = list(opts) + (list(MELTY_OPTIN) if track == "melty" else [])
    return list(dict.fromkeys(keys))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--kit", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--zip")
    ap.add_argument("--exe", default=DEFAULT_EXE)
    ap.add_argument("--dll", default=DEFAULT_DLL)
    ap.add_argument("--src-commit", required=True, help='e.g. "exe=42a9182 dll=96ec63d" (recorded in manifest.json)')
    ap.add_argument("--runtime-dlls", default="D:/recompiled games/SavageWind-0.6.0-alpha.6-windows/Savage Wind",
                    help="the stock Savage Wind folder the runtime DLLs, fonts, pipeline seed and AMD FSR DLLs come from "
                         "(s250: 0.6.0-alpha.6; s212: 0.5.3-alpha.5). Best an unpacked stock zip: only the named files are read")
    ap.add_argument("--no-runtime-dlls", action="store_true", help="do not ship the exe's runtime DLLs (the friend's Savage Wind folder has them)")
    ap.add_argument("--version", default="0.1.0-alpha", help="THE release version: written into manifest.json, which the installer window shows")
    ap.add_argument("--allow-dirty", action="store_true", help="ship tools/ with uncommitted edits (the release is then not reproducible)")
    ap.add_argument("--track", required=True, choices=("github", "melty"),
                    help="(s223) github = the public single-player release (meltycheck must pass); melty = the Melty package's zip")
    ap.add_argument("--optin", action="append", default=[], choices=sorted(optin.OPTIN),
                    help="(s292 melty26) an opt-in sorabuild step ON in THIS package only: the staged tools/sorabuild's targets.txt "
                         "+ manifest.thispc.json take its files (tools/sorabuild/optin.py stage), manifest.json says data.optin; "
                         "the repo's own files stay as they are. --track melty turns nethorse ON by itself (s307 q9)")
    ap.add_argument("--no-optin", action="store_true",
                    help="(s307 q9) no opt-in step at all, not even the Melty track's default nethorse")
    ap.add_argument("--multiplayer", action="store_true",
                    help="(s293 twopkg, github only) the multiplayer download: the UDP room DLL, manifest.json multiplayer: true, "
                         "the zip name %s" % pkgkind.win_asset("<v>", True))
    a = ap.parse_args()
    a.optin = track_optin(a.track, a.optin, a.no_optin)   # (s307 q9) melty: + nethorse unless --no-optin
    if a.multiplayer and a.track != "github":
        raise SystemExit("mkzip: --multiplayer is for --track github only")
    # (s178 S7) the shipped tools/ are the working-tree content of tracked files: refuse uncommitted edits, record the commit
    dirty = subprocess.run(["git", "-C", REPO, "status", "--porcelain", "--", "tools/sorabuild", "tools/installer"],
                           capture_output=True, text=True, check=True).stdout.strip()
    if dirty and not a.allow_dirty:
        raise SystemExit("mkzip: tools/sorabuild + tools/installer have uncommitted changes (commit them, or --allow-dirty):\n" + dirty[:600])
    tools_commit = subprocess.run(["git", "-C", REPO, "rev-parse", "HEAD"], capture_output=True, text=True, check=True).stdout.strip()
    out = os.path.abspath(a.out)
    if os.path.exists(out) and os.listdir(out):
        raise SystemExit("mkzip: %s is not empty (use a new dir)" % out)
    for p in (a.exe, a.dll, os.path.join(a.kit, "kit.json")):
        if not os.path.isfile(p):
            raise SystemExit("mkzip: missing %s" % p)
    stale = kit_mismatch(a.kit)                       # (s291) before anything is written
    if stale:
        raise SystemExit("mkzip: the kit %s does not fit this tree, nothing was packed (make a full kit with "
                         "tools/sorabuild/kit/mkkit.py):\n  " % a.kit + "\n  ".join(stale))
    mism = version_mismatch(a.exe, a.runtime_dlls)   # (s254) before anything is written
    if mism:
        raise SystemExit("mkzip: Savage Wind version mismatch, nothing was packed:\n  " + "\n  ".join(mism))
    miss = dll_misses(a.exe, a.dll)                  # (s255) the DLL was linked against THIS exe's exports
    if miss:
        raise SystemExit("mkzip: %s does not fit %s, nothing was packed: the exe does not export %s%s" % (
            a.dll, a.exe, ", ".join(miss[:8]), " (+%d more)" % (len(miss) - 8) if len(miss) > 8 else ""))
    kind = kind_mismatch(a.track, a.multiplayer, a.dll, a.version, a.zip)   # (s293 twopkg) before anything is written
    if kind:
        raise SystemExit("mkzip: nothing was packed:\n  " + "\n  ".join(kind))
    os.makedirs(out, exist_ok=True)

    # launcher + kit + tools + licenses
    shutil.copy2(os.path.join(HERE, "templates", "Install %s.cmd" % NAME), os.path.join(out, "Install %s.cmd" % NAME))
    # (s184) Update.bat: checks GitHub for a newer release, checks its sha256, runs that release's installer Update on this folder
    shutil.copy2(os.path.join(HERE, "templates", "Update %s.bat" % NAME), os.path.join(out, "Update %s.bat" % NAME))
    shutil.copytree(a.kit, os.path.join(out, "kit"), ignore=shutil.ignore_patterns("__pycache__"))
    n_tools = 0
    for rel in tracked("tools/sorabuild") + tracked("tools/installer"):
        if rel in SKIP_TOOLS or rel.startswith("tools/installer/linux/"):  # (s284: the Linux package is made by package_linux.sh, not shipped in the Windows zip)
            continue
        dst = os.path.join(out, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copy2(os.path.join(REPO, rel), dst)
        n_tools += 1
    if a.optin:  # (s292 melty26) the staged copy only (the targets + manifest the player's build and verify read)
        was, now = optin.stage(a.optin, os.path.join(out, "tools", "sorabuild"), os.path.join(REPO, "tools", "sorabuild"))
        print("mkzip: opt-in %s ON in this package: data build id %s -> %s" % (",".join(a.optin), was, now))
    lic = os.path.join(a.kit, "LICENSES")
    if not os.path.isdir(lic):
        raise SystemExit("mkzip: %s has no LICENSES/ (make the kit with the current mkkit)" % a.kit)
    shutil.copytree(lic, os.path.join(out, "LICENSES"))
    for name in STOCK_LICENSES:  # (s212)
        src = os.path.join(a.runtime_dlls, name)
        if not os.path.isfile(src):
            raise SystemExit("mkzip: %s not found in %s (the stock Savage Wind folder)" % (name, a.runtime_dlls))
        if not os.path.exists(os.path.join(out, "LICENSES", name)):
            shutil.copy2(src, os.path.join(out, "LICENSES", name))
    with open(os.path.join(out, "LICENSES", "bin-runtime-DLLs.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write(BIN_LICENSE_NOTE)

    # bin/: exe + mod DLL + the runtime DLLs the exe imports
    bd = os.path.join(out, "bin")
    os.makedirs(bd)
    shutil.copy2(a.exe, os.path.join(bd, "savagewind.exe"))
    shutil.copy2(a.dll, os.path.join(bd, "sora_mod.dll"))
    imp = [d for d in imports(a.exe) if not d.lower().startswith("api-ms-win-") and d.lower() not in SYSTEM_DLLS]
    unknown = sorted(set(imp) - set(RUNTIME_DLLS))
    if unknown:
        raise SystemExit("mkzip: the exe imports DLLs this builder does not know: %s (add them to RUNTIME_DLLS)" % ", ".join(unknown))
    shipped = []
    if not a.no_runtime_dlls:
        # (s187) ship the exe's runtime DLLs AND everything those import in turn (SDL3.dll -> libiconv-2.dll was missing before)
        known = {d.lower(): d for d in RUNTIME_DLLS}
        todo, seen = list(imp), set()
        while todo:
            d = todo.pop(0)
            if d.lower() in seen:
                continue
            seen.add(d.lower())
            src = os.path.join(a.runtime_dlls, d)
            if not os.path.isfile(src):
                raise SystemExit("mkzip: runtime DLL %s not found in %s" % (d, a.runtime_dlls))
            shutil.copy2(src, os.path.join(bd, d))
            shipped.append(d)
            for sub in imports(src):
                low = sub.lower()
                if low.startswith("api-ms-win-") or low in SYSTEM_DLLS or low in SYSTEM_DLLS_RT or low in seen:
                    continue
                if low not in known:
                    raise SystemExit("mkzip: %s imports %s, which this builder does not know (a Windows DLL -> SYSTEM_DLLS_RT, "
                                     "one to ship -> RUNTIME_DLLS)" % (d, sub))
                todo.append(known[low])
        shipped.sort()
    for name in STOCK_RESOURCES:  # (s212) fonts + licenses + pipeline seed beside the exe, as stock has them
        src = os.path.join(a.runtime_dlls, name)
        if not os.path.isfile(src):
            raise SystemExit("mkzip: %s not found in %s (the stock Savage Wind folder)" % (name, a.runtime_dlls))
        shutil.copy2(src, os.path.join(bd, name))
    # (s227) the colour grades: runtime/color_grade.c asks rt_resource("colour-luts") = <exe folder>/colour-luts, and the exe runs
    # from <install>/bin (both tracks), so without this folder the log says: [colour] LUT "sw:Savage_Wind.cube" not used.
    # Listed in the manifest as "colour-luts/<file>" (the installers copy those names, making the folder).
    luts = os.path.join(a.runtime_dlls, "colour-luts")
    if not os.path.isdir(luts) or not all(os.path.isfile(os.path.join(luts, n)) for n in COLOUR_LUTS):
        raise SystemExit("mkzip: %s is missing or lacks one of %s (the stock Savage Wind folder)" % (luts, ", ".join(COLOUR_LUTS)))
    shutil.copytree(luts, os.path.join(bd, "colour-luts"))
    with open(os.path.join(bd, "kairi_env.txt"), "w", encoding="utf-8", newline="\n") as f:  # (s212, R1)
        f.write(KAIRI_ENV_GITHUB if a.track == "github" else KAIRI_ENV)
    # (the mod DLL's live copies and anything else must never get in)
    binfiles = {}
    for d, dirs, fs in os.walk(bd):
        for n in fs:
            p = os.path.join(d, n)
            binfiles[os.path.relpath(p, bd).replace(os.sep, "/")] = {"size": os.path.getsize(p), "sha256": sha256(p)}
    binfiles = dict(sorted(binfiles.items()))

    # (s292 melty26) the STAGED manifest (= the repo's bytes unless --optin staged one)
    dmp = os.path.join(out, "tools", "sorabuild", "manifest.thispc.json")
    dm = json.load(open(dmp, encoding="utf-8"))
    man = {"release": NAME, "version": a.version, "track": a.track, "made": time.strftime("%Y-%m-%d %H:%M:%S"),
           "source_commit": a.src_commit, "tools_commit": tools_commit, "tools_dirty": bool(dirty), "net_version_note": "players need the very same release (exe + DLL)",
           "data": {"build_id": dm["build_id"], "files": len(dm["files"]),
                    "manifest": "tools/sorabuild/manifest.thispc.json",
                    "manifest_sha256": sha256(dmp)},
           "bin": binfiles, "bin_runtime_dlls_shipped": shipped, "bin_imports_needing_runtime_dlls": imp,
           # (s183) what an Update copies over an older install (installer update.py); written last, so it lists itself too
           "top": sorted(os.listdir(out)) + ["manifest.json"]}
    if a.optin:  # (s292 melty26) melty-setup/build.py sets these config keys true (no key without --optin: the old layout)
        man["data"]["optin"] = list(dict.fromkeys(a.optin))
    if a.multiplayer:   # (s293 twopkg) no key = single player (0.2.x and the single-player download: pkgkind.is_multi)
        man["multiplayer"] = True
    with open(os.path.join(out, "manifest.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(man, f, indent=1)

    # leftovers check: nothing that must not ship (S9)
    bad = forbidden_files(out)  # (s212, R1) Savage Wind's updater files
    for d, dirs, fs in os.walk(out):
        top = os.path.normcase(d) == os.path.normcase(out)
        for n in dirs + fs:
            low = n.lower()
            hit = low in BAD_ANY or (top and low in BAD_TOP) or any(
                fnmatch.fnmatch(low, g.lower()) for g in BAD_GLOB if not (g == "*.pem" and low in KEEP_PEM))
            if hit:
                bad.append(os.path.relpath(os.path.join(d, n), out))
    # a text file of ours that names a dev-PC user path (kit/ is third-party software and is not scanned)
    for base in [out] + [os.path.join(out, x) for x in ("tools", "LICENSES")]:
        for d, dirs, fs in os.walk(base):
            if base == out:
                dirs[:] = []
            for n in fs:
                p = os.path.join(d, n)
                if os.path.splitext(n)[1].lower() in TEXT_EXT and os.path.getsize(p) < 8 << 20:
                    t = open(p, "rb").read().decode("utf-8", "replace").lower()
                    if any(u in t for u in USER_PATH):
                        bad.append(os.path.relpath(p, out) + "  (names a C:/Users path)")
    if a.track == "github":   # (s223) Melty's connector / setup is under Melty's licence: never in the public release
        bad += ["%s  (Melty's, not for the GitHub release: build the DLL with NO_MELTY=1)" % x for x in meltycheck.scan(out)]
    if bad:
        raise SystemExit("mkzip: files that must not ship: %s" % ", ".join(bad[:10]))

    nfiles, size = 0, 0
    for d, _, fs in os.walk(out):
        for n in fs:
            nfiles += 1
            size += os.path.getsize(os.path.join(d, n))
    print("mkzip: %s  %d files, %.1f MB  (tools %d files, bin %d files)" % (out, nfiles, size / 1e6, n_tools, len(binfiles)))
    if a.zip:
        zp = os.path.abspath(a.zip)
        top = pkgkind.zip_top(a.version, a.multiplayer)   # (s293 twopkg: = "%s %s" % (NAME, version) for single player, as before)
        with zipfile.ZipFile(zp, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as z:
            for d, dirs, fs in os.walk(out):
                dirs.sort()
                for n in sorted(fs):
                    p = os.path.join(d, n)
                    z.write(p, top + "/" + os.path.relpath(p, out).replace("\\", "/"))
        print("mkzip: %s  %.1f MB" % (zp, os.path.getsize(zp) / 1e6))


if __name__ == "__main__":
    sys.exit(main())
