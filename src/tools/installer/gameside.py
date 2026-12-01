"""Legend of Kairi installer, last step (s177): the game side. Runs after `verify --expect` passed.

  install_game_side(root, sw_dir, log)
    1. bin/ (savagewind.exe + sora_mod.dll + the runtime DLLs of the release) is checked against manifest.json (size + sha256;
       (s201) a file with an Authenticode signature added, e.g. by Melty, matches when its unsigned bytes do: sorabuild/pesig.py)
       and copied into <root>/bin (when the release folder IS the install root, that is the check only).
    2. two launchers are written into <root> (CRLF .bat):
         Play Legend of Kairi.bat               solo, net off
         Play Legend of Kairi Multiplayer.bat   net on; the friends' Tailscale IPs (PEERS) + the room key (ROOMKEY) go on two marked
                                                lines, kept when this step runs again (s292 mp1b: back after s223; the installer's
                                                Invite friends box writes them: parse_friends / check_key / set_multi_values)
       and (s183) a third one for bug reports:
         Make bug report.bat                    zips the logs + manifest + launchers + savagewind.ini + a systeminfo.txt (Windows, GPU,
                                                driver, RAM) into "Legend of Kairi bug report <date-time>.zip" on the Desktop (no saves, no game files)
       and (s185) two shortcuts with the Legend of Kairi icon that start the first two: "Legend of Kairi.lnk", "Legend of Kairi
       Multiplayer.lnk" (shortcut.ps1; a failure is logged and never stops the install)
       (s293 twopkg) only the MULTIPLAYER download (manifest.json "multiplayer": true, pkgkind.py) writes the Multiplayer launcher
       + its shortcut. The single-player download writes Solo + bug report + one shortcut, as 0.2.5 did, and moves a Multiplayer
       launcher of an earlier multiplayer install aside (remove_old_multiplayer: kept as text in work/removed, friends + room key
       inside, so installing the multiplayer download again brings them back)
    3. (s241) the "AMD test 1 - 4b" files (launchers, Install / Undo, scripts, the 0.1.8 backup folder) leave <root>: remove_amd_tests
    Re-running overwrites bin/ and the launchers; saves (the Savage Wind folder's save\\), data/ and logs/ are never touched.

The mod finds its files through SORA_ROOT (runtime/sora_path.h maps every "D:/SoraBotW/..." default to <SORA_ROOT>/...), the mod DLL
sits next to the exe (runtime/sora_host.c: <exe dir>/sora_mod.dll). The game runs with the Savage Wind folder as its working
directory (its savagewind.ini, extracted\\ game files and save\\), so the player's saves are the ones Savage Wind already uses.
"""
import json
import os
import re
import shutil
import stat
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "sorabuild"))
import pesig  # noqa: E402  (s201: bin/ files with an Authenticode signature added still match the manifest)
sys.path.insert(0, HERE)
import pkgkind  # noqa: E402  (s293 twopkg: which download this is: single player / multiplayer)
RELEASE = os.path.normpath(os.path.join(HERE, "..", ".."))      # the unpacked release folder (bin/, manifest.json)
SOLO = "Play Legend of Kairi.bat"
MULTI = "Play Legend of Kairi Multiplayer.bat"
BUGREPORT = "Make bug report.bat"
BUGREPORT_PS1 = "make_bug_report.ps1"   # (revfix) the PowerShell half: a plain script next to the .bat (no -Command / Invoke-Expression: antivirus flags that)
PLACEHOLDER = "FILL-IN-FRIENDS-TAILSCALE-IP:7790"
# (s292 review L4) set_multi_values said no: the box's values are kept (choices.json), the launcher itself was not changed
FRIENDS_NOT_WRITTEN = ("Your friends + room key are saved here, but Play Legend of Kairi Multiplayer.bat could not be changed (is it "
                       "read-only or open in another program?). Close it and press Save in Invite friends again.")
FRIENDS_LATER = ("your friends + room key are saved here; Play Legend of Kairi Multiplayer.bat is an older release's and gets them "
                 "at the next install or update")
FRIENDS_NAME_PORT_LATER = "Saved. Your name and port go in at the next install or update."
# (s292 mp1b) GitHub multiplayer again (UDP, phase 1 = Tailscale). The DLL side: recon/s292/S292_HELPER_MPCORE.md + MPFIX.md
# (SAVAGEWIND_SORA_NET_KEY required: no key = joins nobody; NET_PEERS = "ip[:port],..." IPv4 only; NET_RELEASE = the release id
# in HELLO). The friends' addresses and the room key live on two marked lines of the Multiplayer .bat (kept by every re-install
# and update: update.NEVER_GLOB keeps the .bat, install_game_side reads the lines back), never in bin/kairi_env.txt: that file is
# a release file (manifest-checked, replaced by every update) and it fills ANY unset variable, so the Solo launcher (which
# clears NET_PEERS) would pick the peers up from it.
NET_PORT = 7790            # runtime/sora_net_proto.h NET_PORT
PORT_MIN, PORT_MAX = 1024, 65535   # runtime/sora_net.h SAVAGEWIND_SORA_NET_PORT
NAME_MAX = 15              # runtime/sora_net_proto.h NET_NAME_MAX
NAME_CHARS = re.compile(r"[A-Za-z0-9 ._-]+")
HOST_CHARS = re.compile(r"[A-Za-z0-9.-]+")
MAX_FRIENDS = 3            # runtime/sora_net_peer.h NET_MAX_PEERS (Windows; the Deck build: 1)
KEY_MIN, KEY_MAX = 12, 64   # (s293 mpsec5, user decision "Require 12+ typed": the game refuses a shorter key too)
KEY_WARN = 12   # (s292 keywarn; since s293 = KEY_MIN: no key that passes check_key gets the warning any more)
KEY_WARN_TEXT = "Short keys are easier to guess. Use Make one, or 12+ characters."
KEY_CHARS = re.compile(r"[A-Za-z0-9 ._-]+")    # safe on a cmd `set "X=..."` line and in sh, easy to read out to a friend
KEY_ALPHABET = "abcdefghjkmnpqrstuvwxyz23456789"   # no i l o 0 1 (read over voice chat)
NEEDED =("savagewind.exe", "sora_mod.dll")
# (s183) the body files the launcher insists on (under data/): without any of them the HUD can work while the KH2 body is missing
KEY_FILES = ("sora_model.bin", "sora_pose.bin", "sora_motion.bin", "forms/roxas_model.bin", "ragmap/sora.bin", "hud/camp_seq.bin")
BUILD_ID_FILE = "BUILD_ID"
GAME_ID_FILE = "GAME_ID"    # (s223) data/GAME_ID: the Savage Wind game code id this release's savagewind.exe carries (the launcher compares)
SW_WANT = "0.6.0-alpha.6"   # (s223, s254: 0.6.0) the Savage Wind version of this release (swsetup.SW_WANT; test_swinstall + mkzip check they agree)
REMOVED_DIR = ("work", "removed")   # (s223) a 0.1.4 Multiplayer launcher is kept here as .txt (its friend's address), never run
CHCP = r'"%SystemRoot%\System32\chcp.com" 65001 >nul'    # (s185 sec) full path: never a chcp from the current directory


def _bat_path(p):
    """a path for a .bat: backslashes, % doubled"""
    return os.path.normpath(p).replace("/", "\\").replace("%", "%%")   # (a MSYS2 python's normpath keeps "/")


def _release_ok(v):
    """(s292 mp1b) a release id safe on a .bat / sh line (mkzip versions: 0.2.4-alpha)"""
    return bool(v) and bool(re.fullmatch(r"[0-9A-Za-z._+-]{1,40}", v))


def launcher_text(multi, sw_dir, peers=PLACEHOLDER, key="", release="", name="", port=NET_PORT):
    """the .bat text (LF here; written as CRLF). The install root is the .bat's own folder (%~dp0).
    (s292 mp1b, neon s304-7) multi: peers = "host_or_ip:port,..." (PLACEHOLDER = none yet), key = the room key ("" = none yet:
    the launcher stops with a message), release = SAVAGEWIND_SORA_NET_RELEASE, name = optional display name ("" = %USERNAME%),
    port = local UDP port (written to SAVAGEWIND_SORA_NET_PORT only when != 7790)."""
    sw = _bat_path(sw_dir)
    title = "Multiplayer" if multi else "Solo"
    port_str = str(port) if isinstance(port, int) and PORT_MIN <= port <= PORT_MAX and port != NET_PORT else ""
    L = ["@echo off"]
    if not sw.isascii():
        L += [CHCP]
    L += ["rem Legend of Kairi - %s. Written by the installer; running the installer again rewrites this file." % title,
          "rem (it keeps your friends' addresses, room key, name and port below). Saves are the ones Savage Wind already uses (its save folder)."]
    if multi:
        L += ["",
              "rem ===== YOUR FRIENDS + YOUR ROOM KEY. Easiest: start Install Legend of Kairi.cmd and press Invite friends, it writes",
              "rem ===== these lines. By hand: right-click this file > Edit.",
              "rem =====   PEERS      = your friends' Tailscale names (tyler-pc) or IPs (100.x.y.z), with :7790, separated by commas (up to 3)",
              "rem =====                example:  set \"PEERS=tyler-pc:7790,100.64.1.2:7790\"",
              "rem =====   ROOMKEY    = the same secret words for everybody who plays together (12 to 64 letters, numbers, spaces, . - _)",
              "rem =====   PLAYERNAME = optional name shown over Sora (1 to 15 chars; empty = your Windows username)",
              "rem =====   NETPORT    = optional local UDP port (1024 to 65535; empty = default 7790)",
              'set "PEERS=%s"' % peers,
              'set "ROOMKEY=%s"' % key,
              'set "PLAYERNAME=%s"' % (name or ""),
              'set "NETPORT=%s"' % port_str,
              "rem ===== nothing else in this file needs changing =====",
              "",
              "rem Everybody has to run the very same Legend of Kairi release. Windows may ask once to allow savagewind.exe",
              "rem through the firewall: say yes (UDP port 7790 must be open between the players)."]
    L += ["setlocal",
          'set "SORA_ROOT=%~dp0"',
          'set "GAME=' + sw + '"',
          'set "EXE=%SORA_ROOT%bin\\savagewind.exe"',
          'set "LOGS=%SORA_ROOT%logs"',
          ""]
    if multi:
        L += ["if not defined PEERS goto :nopeers",
              'if /i "%PEERS:~0,7%"=="FILL-IN" goto :nopeers',
              "if not defined ROOMKEY goto :nokey"]
    # "running" = ANY savagewind.exe process (the friend runs ONE game). No pipe and no find/findstr from PATH: tasklist is called by
    # its full System32 path and its CSV output is read by for /f, so a PATH with GNU find (bash-started cmd) cannot break it.
    L += ['set "SYS=%SystemRoot%\\System32"',
          'if not exist "%SYS%\\tasklist.exe" set "SYS=C:\\Windows\\System32"',
          'for /f "tokens=1 delims=," %%a in (\'""%SYS%\\tasklist.exe" /fi "imagename eq savagewind.exe" /nh /fo csv"\') do if /i "%%~a"=="savagewind.exe" goto :running',
          'if not exist "%EXE%" goto :noexe',
          'if not exist "%GAME%\\savagewind.ini" if not exist "%GAME%\\extracted" goto :nogame',
          "rem (s223) Savage Wind must still be %s (its own updater may have moved it on) and its game code the one this" % SW_WANT,
          "rem release's program was made for (data\\GAME_ID, written by the installer; no file = no check)",
          'set "SWV="',
          'if exist "%GAME%\\sw-manifest.txt" for /f "usebackq tokens=1,2" %%a in ("%GAME%\\sw-manifest.txt") do if "%%a"=="version" if not defined SWV set "SWV=%%b"',
          'if not "%%SWV%%"=="%s" goto :swversion' % SW_WANT,
          'if not exist "%SORA_ROOT%data\\GAME_ID" goto :gameidok',
          'set "GID="',
          'set "HAVEGID="',
          'set /p GID=<"%SORA_ROOT%data\\GAME_ID"',
          'if exist "%GAME%\\extracted\\swgame.dll.id" set /p HAVEGID=<"%GAME%\\extracted\\swgame.dll.id"',
          'if /i not "%GID%"=="%HAVEGID%" goto :gameid',
          ":gameidok",
          "rem (s183) pre-checks: the body files must be there, and data\\BUILD_ID (written by the installer once verify passed) must match",
          "rem manifest.json. A manifest that cannot be read skips the second check (never blocks on a parse problem)."]
    for k in KEY_FILES:
        k = k.replace("/", "\\")
        L += ['if not exist "%%SORA_ROOT%%data\\%s" set "MISSING=%s" & goto :incomplete' % (k, k)]
    L += ['set "WANT="',
          'set "HAVE="',
          'if exist "%SORA_ROOT%manifest.json" for /f "usebackq tokens=1,2 delims=:, " %%a in ("%SORA_ROOT%manifest.json") do if "%%~a"=="build_id" if not defined WANT set "WANT=%%~b"',
          "if not defined WANT goto :idok",
          'if not exist "%SORA_ROOT%data\\BUILD_ID" goto :otherversion',
          'set /p HAVE=<"%SORA_ROOT%data\\BUILD_ID"',
          'if /i not "%HAVE%"=="%WANT%" goto :otherversion',
          ":idok",
          "",
          'if not exist "%LOGS%" mkdir "%LOGS%"',
          'if exist "%LOGS%\\last.log" move /y "%LOGS%\\last.log" "%LOGS%\\prev.log" >nul',
          "",
          "set SAVAGEWIND_SORA=1",
          "set SAVAGEWIND_SORA_RELOAD=0",
          'set "SAVAGEWIND_SORA_LIVE="',
          "rem the mod's own files (built by the installer) are under %SORA_ROOT%data"]
    if multi:
        L += ["rem multiplayer: UDP port 7790; shared enemy HP, enemies act the same, enemy attacks synced. The room's other",
              "rem co-op parts (loot, map objects, menus that do not pause, the room clock) are on by the mod's own defaults in a",
              "rem room with a key (as in a Melty room); shared world flags stay off. SORA_SOLO must be 0 here, never empty:",
              "rem savagewind.exe fills an unset one with 1 from bin\\kairi_env.txt (a plain start stays solo) and co-op would be off",
              "set SAVAGEWIND_SORA_SOLO=0",
              "set SAVAGEWIND_SORA_NET=1",
              'if defined PLAYERNAME (set "SAVAGEWIND_SORA_NET_NAME=%PLAYERNAME%") else (set "SAVAGEWIND_SORA_NET_NAME=%USERNAME%")',
              'if defined NETPORT if not "%NETPORT%"=="7790" set "SAVAGEWIND_SORA_NET_PORT=%NETPORT%"',
              'set "SAVAGEWIND_SORA_NET_PEERS=%PEERS%"',
              'set "SAVAGEWIND_SORA_NET_KEY=%ROOMKEY%"']
        if _release_ok(release):
            L += ['set "SAVAGEWIND_SORA_NET_RELEASE=%s"' % release]
        L += ["set SAVAGEWIND_LINK_EDMG=1",
              "set SAVAGEWIND_LINK_ESYNC=1",
              "rem enemy attacks synced: 3 = the copy's attack runs in the game's AI phase (s182: 0.05 ms per step, 0 = off)",
              "set SAVAGEWIND_LINK_ESYNC_ATK=3"]
    else:
        L += ["rem solo: multiplayer off (s223: this release plays on your own; SORA_SOLO also keeps the mod's co-op code off)",
              "set SAVAGEWIND_SORA_SOLO=1",
              "set SAVAGEWIND_SORA_NET=0",
              'set "SAVAGEWIND_SORA_NET_PEERS="',
              "set SAVAGEWIND_LINK_EDMG=0",
              "set SAVAGEWIND_LINK_ESYNC=0",
              "set SAVAGEWIND_LINK_ESYNC_ATK=0"]
    L += ["rem (s223) Savage Wind's own update check off (it would offer the stock program over the mod's), and the",
          "rem vertex-copy feature (new in Savage Wind 0.5.3) off (s219: about 14 fps less after a death / load with the mod)",
          "set SAVAGEWIND_NO_UPDATE_CHECK=1",
          "set SAVAGEWIND_VK_VDYN=0"]
    L += ["rem title logos, when this release has them (remove = BotW's own logos)",
          'if exist "%SORA_ROOT%data\\logo\\Logo3DGameTitle_00.bin" set "SAVAGEWIND_LOGO_TEX=%SORA_ROOT%data\\logo\\Logo3DGameTitle_00.bin"',
          'if exist "%SORA_ROOT%data\\logo\\Logo2D_00.bin" set "SAVAGEWIND_LOGO2D_TEX=%SORA_ROOT%data\\logo\\Logo2D_00.bin"',
          'if exist "%SORA_ROOT%data\\overlay\\Pack\\Title.pack" set "SAVAGEWIND_ROMFS_OVERLAY=%SORA_ROOT%data\\overlay"',
          "",
          'cd /d "%GAME%" || (pause & exit /b 1)',
          "rem the child cmd reads EXE and LOGS from its environment: the path never sits on the start line, so & ^ ( ) in it cannot break it",
          'start "Legend of Kairi - %s" /min "%%SystemRoot%%\\System32\\cmd.exe" /c ""%%%%EXE%%%%" extracted --no-launch-flags > "%%%%LOGS%%%%\\last.log" 2>&1"' % title]
    L += ["exit /b 0",
          "",
          ":running",
          "echo Legend of Kairi (Savage Wind) is already running. Close that game window first, then start this again.",
          "pause",
          "exit /b 1",
          ":noexe",
          'echo The game program is missing: "%EXE%"',
          "echo Run Install Legend of Kairi again.",
          "pause",
          "exit /b 1",
          ":incomplete",
          "echo Legend of Kairi's files are incomplete (%MISSING% is missing).",
          "echo Run Install Legend of Kairi.cmd again (choose Update if you had an older version).",
          "pause",
          "exit /b 1",
          ":otherversion",
          "echo Legend of Kairi's files are from another version.",
          "echo Run Install Legend of Kairi.cmd and choose Update.",
          "pause",
          "exit /b 1",
          ":swversion",
          "if not defined SWV set \"SWV=an unknown version\"",
          "echo Your Savage Wind folder has Savage Wind %SWV%, but this Legend of Kairi is made for Savage Wind " + SW_WANT + ".",
          "echo Did Savage Wind update itself? Wait for a Legend of Kairi release made for that version, or unpack",
          "echo Savage Wind " + SW_WANT + " into that folder again and run Install Legend of Kairi.cmd. Folder: \"%GAME%\"",
          "pause",
          "exit /b 1",
          ":gameid",
          "echo Savage Wind's game code in your Savage Wind folder is not the one this Legend of Kairi was made for.",
          "echo (Savage Wind set it up again, or it is another version's.) Run Install Legend of Kairi.cmd again: it fixes it.",
          "pause",
          "exit /b 1",
          ":nogame",
          'echo The Savage Wind folder was not found: "%GAME%"',
          "echo Run Install Legend of Kairi again and pick the Savage Wind folder.",
          "pause",
          "exit /b 1"]
    if multi:
        L += [":nopeers",
              "echo This is the Multiplayer launcher, and it still needs your friends' addresses.",
              "echo Start Install Legend of Kairi.cmd in this folder and press Invite friends: put in each friend's Tailscale",
              "echo name (like tyler-pc) or address (like 100.101.102.103), and a room key. Or right-click this file, choose Edit,",
              "echo and fill in the lines that start with set PEERS and set ROOMKEY. To play alone use Play Legend of Kairi.bat.",
              "pause",
              "exit /b 1",
              ":nokey",
              "echo This is the Multiplayer launcher, and it still needs a room key: the same secret words for everybody",
              "echo who plays together. Start Install Legend of Kairi.cmd in this folder and press Invite friends (it can make",
              "echo one for you), or right-click this file, choose Edit, and fill in the line that starts with set ROOMKEY.",
              "pause",
              "exit /b 1"]
    return "\r\n".join(L) + "\r\n"


# The PowerShell half of "Make bug report.bat": make_bug_report.ps1 next to it, run with -File (no path ever sits on a command line:
# SORA_ROOT / GAME travel in the environment, where & ^ % ! ( ) are plain).
BUGREPORT_PS = r'''$ErrorActionPreference = 'Continue'
# the .bat's %~dp0 may be an 8.3 short path (C:\PROGRA~1\...): resolve every part to its long name, so names cut from it are right
function Get-LongPath([string]$p) {
    $p = [IO.Path]::GetFullPath($p).TrimEnd('\')
    $r = [IO.Path]::GetPathRoot($p).TrimEnd('\')
    $cur = $r
    foreach ($c in $p.Substring($r.Length).Split('\')) {
        if (-not $c) { continue }
        $next = $null
        try { $m = @([IO.Directory]::GetFileSystemEntries($cur + '\', $c)); if ($m.Count -ge 1) { $next = $m[0] } } catch { }
        if ($next) { $cur = $next } else { $cur = $cur + '\' + $c }
    }
    return $cur
}
$root = Get-LongPath $env:SORA_ROOT
$game = $env:GAME
$stamp = Get-Date -Format 'yyyy-MM-dd_HH-mm-ss'
$desk = [Environment]::GetFolderPath('Desktop')
if (-not $desk -or -not (Test-Path -LiteralPath $desk)) { $desk = Join-Path $env:USERPROFILE 'Desktop' }
if (-not (Test-Path -LiteralPath $desk)) { $desk = $root }
if ($env:KAIRI_BUGREPORT_DIR -and (Test-Path -LiteralPath $env:KAIRI_BUGREPORT_DIR)) { $desk = $env:KAIRI_BUGREPORT_DIR }   # (tests)
$zip = Join-Path $desk ('Legend of Kairi bug report ' + $stamp + '.zip')
$stage = Join-Path ([IO.Path]::GetTempPath()) ('kairi_bugreport_' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $stage -Force | Out-Null
$notes = New-Object System.Collections.ArrayList

# copy a file even while the game still has it open for writing; a file over 40 MB keeps only its last 40 MB
function Copy-Shared([string]$src, [string]$dst) {
    try {
        $share = [IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete
        $in = New-Object IO.FileStream($src, [IO.FileMode]::Open, [IO.FileAccess]::Read, $share)
        try {
            $max = 40MB
            if ($in.Length -gt $max) { $in.Seek(-$max, [IO.SeekOrigin]::End) | Out-Null }
            $out = [IO.File]::Create($dst)
            try { $in.CopyTo($out) } finally { $out.Dispose() }
        } finally { $in.Dispose() }
        return $true
    } catch { [void]$notes.Add('could not copy ' + $src + ': ' + $_.Exception.Message); return $false }
}
function Put-Files([string]$dir, [string]$filter, [string]$sub) {
    if (-not (Test-Path -LiteralPath $dir)) { [void]$notes.Add('missing folder: ' + $dir); return }
    $items = @(Get-ChildItem -LiteralPath $dir -Filter $filter -File -ErrorAction SilentlyContinue)
    if ($items.Count -eq 0) { [void]$notes.Add('no ' + $filter + ' in ' + $dir); return }
    $d = Join-Path $stage $sub
    New-Item -ItemType Directory -Path $d -Force | Out-Null
    foreach ($f in $items) { [void](Copy-Shared $f.FullName (Join-Path $d $f.Name)) }
}

Put-Files (Join-Path $root 'logs') '*.log' 'logs'
Put-Files (Join-Path $root 'work\logs') '*.log' 'work_logs'
Put-Files $root 'manifest.json' 'install_folder'
Put-Files $root '*.bat' 'launchers'
Put-Files $root '*.ps1' 'launchers'
# the zip copy of the multiplayer launcher does not carry the friends' IP list (it is a personal address), the room key, or the player name.
# (s292 review L3, neon s304-10 #25) anywhere in a line (rem lines and hand edits too): after PEERS= / ROOMKEY= / NET_KEY= / PLAYERNAME= /
# NET_NAME= the rest of the line goes, unless the value is a %variable% (the launcher's own SAVAGEWIND_SORA_NET_KEY=%ROOMKEY% /
# SAVAGEWIND_SORA_NET_NAME=%PLAYERNAME%) or empty
try {
    $ld = Join-Path $stage 'launchers'
    if (Test-Path -LiteralPath $ld) {
        foreach ($f in @(Get-ChildItem -LiteralPath $ld -Filter '*.bat' -File)) {
            $t = [IO.File]::ReadAllText($f.FullName)
            $t2 = [regex]::Replace($t, '(?im)((?:PEERS|ROOMKEY|NET_KEY|PLAYERNAME|NET_NAME)[ \t]*=)(?![ \t]*(?:%|"?[ \t]*\r?$))[^\r\n]*', '${1}<removed>')
            if ($t2 -ne $t) { [IO.File]::WriteAllText($f.FullName, $t2, (New-Object Text.UTF8Encoding($false))) }
        }
    }
} catch { [void]$notes.Add('could not blank the PEERS value: ' + $_.Exception.Message) }
if ($game) { Put-Files $game 'savagewind.ini' 'savagewind_folder' }

# what is installed, by name and size only (no file content): shows a missing or empty data file at a glance
try {
    $dd = Join-Path $root 'data'
    if (Test-Path -LiteralPath $dd) {
        Get-ChildItem -LiteralPath $dd -Recurse -File -ErrorAction SilentlyContinue | Select-Object -First 3000 |
            ForEach-Object { $_.FullName.Substring($root.Length + 1) + '  ' + $_.Length } |
            Set-Content -LiteralPath (Join-Path $stage 'data_listing.txt') -Encoding UTF8
    } else { [void]$notes.Add('no data folder in ' + $root) }
} catch { [void]$notes.Add('data listing failed: ' + $_.Exception.Message) }

# systeminfo.txt
$si = New-Object System.Collections.ArrayList
function Add-Line([string]$t) { [void]$si.Add($t) }
Add-Line ('Legend of Kairi bug report ' + $stamp)
Add-Line ('install folder: ' + $root)
Add-Line ('Savage Wind folder: ' + $game)
try {
    $os = Get-CimInstance Win32_OperatingSystem
    Add-Line ('Windows: ' + $os.Caption + ' ' + $os.Version + ' (build ' + $os.BuildNumber + ', ' + $os.OSArchitecture + ')')
} catch { Add-Line ('Windows: ' + [Environment]::OSVersion.VersionString + ' (details failed: ' + $_.Exception.Message + ')') }
try {
    foreach ($c in @(Get-CimInstance Win32_Processor)) { Add-Line ('CPU: ' + $c.Name.Trim() + ', ' + $c.NumberOfCores + ' cores') }
} catch { Add-Line 'CPU: unknown' }
try {
    $cs = Get-CimInstance Win32_ComputerSystem
    Add-Line ('RAM: ' + [math]::Round($cs.TotalPhysicalMemory / 1GB, 1) + ' GB')
} catch { Add-Line 'RAM: unknown' }
$gpuOk = $false
try {
    foreach ($g in @(Get-CimInstance Win32_VideoController)) {
        $gpuOk = $true
        Add-Line ('GPU: ' + $g.Name + ' | driver ' + $g.DriverVersion + ' (' + $g.DriverDate + ') | status ' + $g.Status)
    }
} catch { Add-Line ('GPU (CIM) failed: ' + $_.Exception.Message) }
if (-not $gpuOk) {
    try {
        $w = & (Join-Path $env:SystemRoot 'System32\wbem\wmic.exe') path win32_VideoController get Name,DriverVersion /format:list 2>$null
        foreach ($l in $w) { if ($l -and $l.Trim()) { Add-Line ('GPU (wmic): ' + $l.Trim()) } }
    } catch { Add-Line 'GPU: unknown' }
}
try {
    $drv = (Get-Item -LiteralPath $root).PSDrive
    if ($drv) { Add-Line ('free disk space on ' + $drv.Name + ': ' + [math]::Round($drv.Free / 1GB, 1) + ' GB') }
} catch { }
foreach ($n in $notes) { Add-Line ('note: ' + $n) }
$si | Set-Content -LiteralPath (Join-Path $stage 'systeminfo.txt') -Encoding UTF8

# (s235, issue 2) vulkaninfo.txt: what the graphics driver itself reports (formats, limits, extensions). The driver installs
# vulkaninfo.exe in System32; full path, own process, 30 s limit (a hung driver must not hang the report). Scrubbed below like every .txt.
# (s293 bugzip) its output is read through pipes into memory, never into a file it holds open: a stopped vulkaninfo (or a child it
# started) kept vulkaninfo_err.txt locked and then no zip was made. On this RTX 3060 Ti (driver 617.14) the full report hangs in the
# video profile part with or without the Vulkan layers; --summary finishes in 0.5 s. So: try 1 = the full report (30 s; what it wrote
# before it was stopped is kept), try 2 (only when try 1 did not finish or failed) = --summary with the implicit layers off (15 s).
# vulkaninfo_notes.txt says what each try did.
function Run-Limited([string]$exe, [string]$argline, [bool]$noLayers, [int]$ms) {
    $r = @{ out = ''; err = ''; done = $false; code = $null; ms = 0; gone = $true; open = $false; fail = $null }
    try {
        $psi = New-Object Diagnostics.ProcessStartInfo($exe)
        $psi.Arguments = $argline
        $psi.UseShellExecute = $false
        $psi.CreateNoWindow = $true
        $psi.RedirectStandardInput = $true     # closed at once: an old vulkaninfo that waits for a key press gets end-of-input
        $psi.RedirectStandardOutput = $true
        $psi.RedirectStandardError = $true
        $psi.StandardOutputEncoding = [Text.Encoding]::GetEncoding(28591)   # Latin-1: the bytes as they are (the scrub reads them so)
        $psi.StandardErrorEncoding = [Text.Encoding]::GetEncoding(28591)
        if ($noLayers) { $psi.EnvironmentVariables['VK_LOADER_LAYERS_DISABLE'] = '~implicit~' }
        $sw = [Diagnostics.Stopwatch]::StartNew()
        $p = [Diagnostics.Process]::Start($psi)
        try { $p.StandardInput.Close() } catch { }
    } catch { $r.fail = $_.Exception.Message; return $r }
    $rd = @(@{ s = $p.StandardOutput; b = (New-Object Text.StringBuilder); buf = (New-Object char[] 65536); t = $null; eof = $false },
            @{ s = $p.StandardError; b = (New-Object Text.StringBuilder); buf = (New-Object char[] 65536); t = $null; eof = $false })
    # read both pipes until both end and the program is gone, or until $until ms
    function Pump([int]$until) {
        while ($true) {
            $got = $false
            foreach ($x in $rd) {
                if ($x.eof) { continue }
                if ($null -eq $x.t) { try { $x.t = $x.s.ReadAsync($x.buf, 0, $x.buf.Length) } catch { $x.eof = $true; continue } }
                if ($x.t.IsCompleted) {
                    $n = 0
                    try { $n = $x.t.Result } catch { $n = 0 }
                    $x.t = $null
                    if ($n -le 0) { $x.eof = $true } else { if ($x.b.Length -lt 16MB) { [void]$x.b.Append($x.buf, 0, $n) }; $got = $true }
                }
            }
            if ($rd[0].eof -and $rd[1].eof -and $p.HasExited) { return }
            if ($sw.ElapsedMilliseconds -ge $until) { return }
            if (-not $got) { Start-Sleep -Milliseconds 25 }
        }
    }
    Pump $ms
    $r.ms = $sw.ElapsedMilliseconds
    $r.done = $p.HasExited
    if ($r.done) {
        try { $r.code = $p.ExitCode } catch { }
    } else {
        try { $p.Kill() } catch { }
        try { $r.gone = $p.WaitForExit(5000) } catch { $r.gone = $false }   # Kill only asks Windows: wait (5 s at most) until it is really gone
    }
    Pump ([int]$sw.ElapsedMilliseconds + 2000)    # what was still in the pipes (2 s at most: a child it started may hold them open)
    $r.open = -not ($rd[0].eof -and $rd[1].eof)
    $r.out = $rd[0].b.ToString()
    $r.err = $rd[1].b.ToString()
    if (-not $r.open) { try { $p.Dispose() } catch { } }   # pipes still open: no Dispose (closing a pipe with a read still waiting can block)
    return $r
}
function Try-Line([string]$what, $r, [int]$ms) {
    if ($r.fail) { return $what + ': could not start: ' + $r.fail }
    $s = $what + ': '
    if ($r.done) { $s += 'finished in ' + [math]::Round($r.ms / 1000.0, 1) + ' s, exit code ' + $r.code }
    else {
        $s += 'did not finish in ' + [math]::Round($ms / 1000.0) + ' s: stopped'
        if (-not $r.gone) { $s += ' (still running 5 s after it was stopped)' }
    }
    if ($r.open) { $s += '; its output pipes were still open (a child process holds them), the rest of its output is lost' }
    return $s + '; ' + $r.out.Length + ' bytes of output, ' + $r.err.Length + ' bytes of errors'
}
try {
    $vi = Join-Path $env:SystemRoot 'System32\vulkaninfo.exe'
    if ($env:KAIRI_BUGREPORT_VULKANINFO) { $vi = $env:KAIRI_BUGREPORT_VULKANINFO }   # (tests) a stand-in that hangs
    $vms = 30000
    if ($env:KAIRI_BUGREPORT_VK_MS -match '^\d{3,6}$') { $vms = [int]$env:KAIRI_BUGREPORT_VK_MS }   # (tests)
    if (Test-Path -LiteralPath $vi) {
        $L1v = [Text.Encoding]::GetEncoding(28591)
        $vn = New-Object System.Collections.ArrayList
        Write-Host ('Asking the graphics driver (vulkaninfo), this can take up to ' + [math]::Round(($vms + 29000) / 1000.0) + ' seconds...')
        $r1 = Run-Limited $vi '' $false $vms
        [void]$vn.Add((Try-Line 'try 1, vulkaninfo (full report, Vulkan layers on)' $r1 $vms))
        if (-not $r1.fail) {
            [IO.File]::WriteAllText((Join-Path $stage 'vulkaninfo.txt'), $r1.out, $L1v)
            if ($r1.err.Length -gt 0) { [IO.File]::WriteAllText((Join-Path $stage 'vulkaninfo_err.txt'), $r1.err, $L1v) }
            if (-not $r1.done) { [void]$vn.Add('vulkaninfo.txt holds what it wrote before it was stopped (cut off at the end)') }
        } else {
            [IO.File]::WriteAllText((Join-Path $stage 'vulkaninfo.txt'), ('vulkaninfo failed: ' + $r1.fail), $L1v)
        }
        if (-not $r1.fail -and (-not $r1.done -or $r1.code -ne 0)) {
            Write-Host 'vulkaninfo did not finish: asking for its short summary instead (Vulkan layers off)...'
            $r2 = Run-Limited $vi '--summary' $true 15000
            [void]$vn.Add((Try-Line 'try 2, vulkaninfo --summary (VK_LOADER_LAYERS_DISABLE=~implicit~)' $r2 15000))
            if (-not $r2.fail) {
                [IO.File]::WriteAllText((Join-Path $stage 'vulkaninfo_summary.txt'), $r2.out, $L1v)
                if ($r2.err.Length -gt 0) { [IO.File]::WriteAllText((Join-Path $stage 'vulkaninfo_summary_err.txt'), $r2.err, $L1v) }
            }
        }
        $vn | Set-Content -LiteralPath (Join-Path $stage 'vulkaninfo_notes.txt') -Encoding ASCII
    } else {
        Set-Content -LiteralPath (Join-Path $stage 'vulkaninfo.txt') -Value ('vulkaninfo.exe not found in ' + (Join-Path $env:SystemRoot 'System32')) -Encoding ASCII
    }
} catch {
    try { Set-Content -LiteralPath (Join-Path $stage 'vulkaninfo_notes.txt') -Value ('vulkaninfo failed: ' + $_.Exception.Message) -Encoding ASCII } catch { }
    if (-not (Test-Path -LiteralPath (Join-Path $stage 'vulkaninfo.txt'))) {
        try { Set-Content -LiteralPath (Join-Path $stage 'vulkaninfo.txt') -Value ('vulkaninfo failed: ' + $_.Exception.Message) -Encoding ASCII } catch { }
    }
}
# (tests, s293) a file in the report folder that stays locked while the zip is made: it must be left out with a note, and the zip still made
$testLock = $null
if ($env:KAIRI_BUGREPORT_TEST_LOCK -match '^[A-Za-z0-9_]{1,40}\.txt$') {
    try {
        $tl = Join-Path $stage $env:KAIRI_BUGREPORT_TEST_LOCK
        [IO.File]::WriteAllText($tl, 'locked')
        $testLock = New-Object IO.FileStream($tl, [IO.FileMode]::Open, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
    } catch { }
}

# (s185 sec) privacy scrub: every file in the report folder is read as bytes (Latin-1 keeps the bytes as they are, so UTF-8 text round-trips),
# friends' IPs, Windows user names and this PC's name are replaced, and a file that cannot be scrubbed is LEFT OUT of the zip (never shipped as it is).
$scrubExt = @('.log', '.txt', '.bat', '.cmd', '.ps1', '.json', '.ini', '.md', '.csv', '.xml', '.cfg', '.conf', '.yaml', '.yml')
$L1 = [Text.Encoding]::GetEncoding(28591)
$rxOpt = [Text.RegularExpressions.RegexOptions]::IgnoreCase
$rxIp4 = New-Object Text.RegularExpressions.Regex('(?<!\d)(?<!\d\.)(?:(?:25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)\.){3}(?:25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)(?!\d)(?!\.\d)')
$rxIp6a = New-Object Text.RegularExpressions.Regex('(?<![0-9A-Fa-f:])(?:[0-9A-Fa-f]{1,4}:){7}[0-9A-Fa-f]{1,4}(?![0-9A-Fa-f:])')
$rxIp6b = New-Object Text.RegularExpressions.Regex('(?<![0-9A-Fa-f:])(?:[0-9A-Fa-f]{1,4}:){2,7}:(?:[0-9A-Fa-f]{1,4}(?::[0-9A-Fa-f]{1,4}){0,5})?(?![0-9A-Fa-f:])')
$rxIp6c = New-Object Text.RegularExpressions.Regex('(?<![0-9A-Fa-f:])fe80::(?:[0-9A-Fa-f]{1,4}(?::[0-9A-Fa-f]{1,4}){0,6})?(?:%\w+)?', $rxOpt)
$rxUsers = New-Object Text.RegularExpressions.Regex('([\\/]Users[\\/]+)[^\\/\r\n"<>|:*?]+', $rxOpt)
$rxJoin1 = New-Object Text.RegularExpressions.Regex('(\bjoined:[ \t]*)(?!<player>)([^\r\n]*?)(?=[ \t]+(?:(?:\d{1,3}\.){3}\d{1,3}|\[[0-9A-Fa-f:]+\])(?::\d+)?[ \t]*\r?$)', ([Text.RegularExpressions.RegexOptions]::IgnoreCase -bor [Text.RegularExpressions.RegexOptions]::Multiline))
$rxJoin2 = New-Object Text.RegularExpressions.Regex('(\bjoined:[ \t]*)(?!<player>)[^\s]+', $rxOpt)
$rxTsNet = New-Object Text.RegularExpressions.Regex('(?<![A-Za-z0-9.-])[A-Za-z0-9](?:[A-Za-z0-9.-]{0,245})\.ts\.net\.?(?![A-Za-z0-9.-])', $rxOpt)
$rxNetName = New-Object Text.RegularExpressions.Regex('((?:PLAYERNAME|SAVAGEWIND_SORA_NET_NAME)[ \t]*=)(?![ \t]*(?:%|"?[ \t]*\r?$))[^\r\n]*', ([Text.RegularExpressions.RegexOptions]::IgnoreCase -bor [Text.RegularExpressions.RegexOptions]::Multiline))
$ip4Eval = [Text.RegularExpressions.MatchEvaluator]{ param($m) if ($m.Value -eq '127.0.0.1' -or $m.Value -eq '0.0.0.0') { $m.Value } else { '<ip>' } }
function Latin1-Of([string]$s) { return $L1.GetString([Text.Encoding]::UTF8.GetBytes($s)) }
$wholeWords = New-Object System.Collections.ArrayList
foreach ($pair in @(@($env:USERNAME, '<user>'), @($env:COMPUTERNAME, '<pc>'))) {
    $n = [string]$pair[0]
    if ($n -and $n.Trim().Length -ge 3) {
        $n = $n.Trim()
        foreach ($variant in @($n, (Latin1-Of $n))) {
            $rx = New-Object Text.RegularExpressions.Regex(('(?<![A-Za-z0-9_])' + [regex]::Escape($variant) + '(?![A-Za-z0-9_])'), $rxOpt)
            [void]$wholeWords.Add(@($rx, $pair[1]))
        }
    }
}
function Scrub-Text([string]$t) {
    $t = $rxNetName.Replace($t, '${1}<removed>')
    $t = $rxJoin1.Replace($t, '${1}<player>')    # the player name before the address
    $t = $rxJoin2.Replace($t, '${1}<player>')
    $t = $rxTsNet.Replace($t, '<tailscale>')
    $t = $rxUsers.Replace($t, '${1}<user>')
    $t = $rxIp4.Replace($t, $ip4Eval)
    $t = $rxIp6a.Replace($t, '<ip>')
    $t = $rxIp6b.Replace($t, '<ip>')
    $t = $rxIp6c.Replace($t, '<ip>')
    foreach ($w in $wholeWords) { $t = $w[0].Replace($t, $w[1]) }
    return $t
}
$scrubNotes = New-Object System.Collections.ArrayList
$nScrubbed = 0
# (s293 bugzip) the zip is written here, entry by entry, from the SCRUBBED bytes only: a file that cannot be read or scrubbed is not in
# it (scrub_notes.txt says so) and no longer stops the zip, even when it cannot be removed from the report folder either
$code = 0
$za = $null
$zfs = $null
$zipErr = $null
try {
    Add-Type -AssemblyName System.IO.Compression -ErrorAction Stop
    $zfs = New-Object IO.FileStream($zip, [IO.FileMode]::Create, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
    $za = New-Object IO.Compression.ZipArchive($zfs, [IO.Compression.ZipArchiveMode]::Create)
} catch { $zipErr = $_.Exception.Message }
function Add-Entry([string]$name, [byte[]]$data) {
    if (-not $za -or $zipErr) { return }
    try {
        $e = $za.CreateEntry($name.Replace('\', '/'), [IO.Compression.CompressionLevel]::Optimal)
        $s = $e.Open()
        try { $s.Write($data, 0, $data.Length) } finally { $s.Dispose() }
    } catch { $script:zipErr = $_.Exception.Message }
}
# a file another program has open for a moment (a virus scanner on a fresh file): 3 tries, 0.4 s apart
function Read-Retry([string]$path) {
    for ($i = 0; ; $i++) {
        try { return ,[IO.File]::ReadAllBytes($path) } catch { if ($i -ge 2) { throw }; Start-Sleep -Milliseconds 400 }
    }
}
foreach ($f in @(Get-ChildItem -LiteralPath $stage -Recurse -File -ErrorAction SilentlyContinue)) {
    $rel = $f.FullName.Substring($stage.Length + 1)
    $ok = $false
    try {
        if ($scrubExt -contains $f.Extension.ToLowerInvariant()) {
            $bytes = Read-Retry $f.FullName
            $hasNul = [Array]::IndexOf($bytes, [byte]0) -ge 0
            $u16 = $bytes.Length -ge 2 -and (($bytes[0] -eq 0xFF -and $bytes[1] -eq 0xFE) -or ($bytes[0] -eq 0xFE -and $bytes[1] -eq 0xFF))
            if (-not ($hasNul -and $u16)) {
                $t = $L1.GetString($bytes)
                # (s185 review) a log with stray NUL bytes (a crash or power cut in the middle of a write) is the one the report is
                # for: the NULs are dropped and the rest is scrubbed like any text, instead of leaving the whole log out
                if ($hasNul) { $t = $t.Replace([string][char]0, ''); [void]$scrubNotes.Add('NUL bytes removed: ' + $rel) }
                $t2 = Scrub-Text $t
                $sb = $L1.GetBytes($t2)
                # the scrubbed text also goes back into the report folder (it is shown when the zip cannot be made); best effort
                if ($hasNul -or ($t2 -cne $t)) { try { [IO.File]::WriteAllBytes($f.FullName, $sb) } catch { } }
                $ok = $true
                $nScrubbed++
                Add-Entry $rel $sb
            } else { [void]$scrubNotes.Add('left out (not plain text): ' + $rel) }
        } else { [void]$scrubNotes.Add('left out (not a text file type): ' + $rel) }
    } catch { [void]$scrubNotes.Add('left out (could not be read or scrubbed: ' + $_.Exception.Message + '): ' + $rel) }
    if (-not $ok) {
        try { Remove-Item -LiteralPath $f.FullName -Force -ErrorAction Stop } catch { [void]$scrubNotes.Add('could not be removed from the report folder either (still not in the zip): ' + $rel) }
    }
}
[void]$scrubNotes.Insert(0, 'privacy scrub: ' + $nScrubbed + ' text files scrubbed (IP addresses -> <ip>, Windows user / PC name and player names -> <user> <pc> <player>)')
# (s293 review F1) the notes go through the same scrub: an exception text holds the report folder's path (%TEMP% = the user name)
$snText = Scrub-Text (($scrubNotes -join "`r`n") + "`r`n")
Set-Content -LiteralPath (Join-Path $stage 'scrub_notes.txt') -Value $snText -Encoding UTF8 -NoNewline
Add-Entry 'scrub_notes.txt' ([Text.Encoding]::UTF8.GetBytes($snText))
if ($testLock) { try { $testLock.Dispose() } catch { } }

try {
    if ($za) { $za.Dispose() }
    if ($zfs) { $zfs.Dispose() }
} catch { if (-not $zipErr) { $zipErr = $_.Exception.Message } }
try {
    if ($zipErr) {
        try { if (Test-Path -LiteralPath $zip) { Remove-Item -LiteralPath $zip -Force } } catch { }
        throw $zipErr
    }
    Write-Host ''
    Write-Host 'Done. The bug report is here:'
    Write-Host ('  ' + $zip)
    Write-Host 'Send that one file to Tyler (tvllerr) and say what you saw. It holds no save files and no game files.'
} catch {
    Write-Host ''
    Write-Host ('Could not make the zip: ' + $_.Exception.Message)
    Write-Host ('The collected files are in: ' + $stage)
    $code = 1
    $stage = $null
}
if ($stage) { Remove-Item -LiteralPath $stage -Recurse -Force -ErrorAction SilentlyContinue }
exit $code
'''


def bugreport_text(sw_dir):
    """"Make bug report.bat" (LF here; written as CRLF): the cmd half sets SORA_ROOT / GAME and runs make_bug_report.ps1 (next to it,
    bugreport_ps_text()) with -File. Nothing is ever put on a command line but the script's own path."""
    sw = _bat_path(sw_dir)
    L = ["@echo off"]
    if not sw.isascii():
        L += [CHCP]
    L += ["rem Legend of Kairi - Make bug report. Written by the installer; running the installer again rewrites this file.",
          "rem Double-click it after something went wrong: it puts ONE zip on your Desktop (game logs, install logs, the launchers,",
          "rem savagewind.ini and a systeminfo.txt with Windows / graphics card / driver / RAM). No saves, no game files.",
          "setlocal",
          'set "SORA_ROOT=%~dp0"',
          'set "GAME=' + sw + '"',
          r'set "PS=%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe"',
          r'if not exist "%PS%" set "PS=C:\Windows\System32\WindowsPowerShell\v1.0\powershell.exe"',
          'if not exist "%~dp0' + BUGREPORT_PS1 + '" (',
          "    echo " + BUGREPORT_PS1 + " is missing next to this file. Run the Legend of Kairi installer again.",
          "    pause",
          "    exit /b 1",
          ")",
          "echo Making the Legend of Kairi bug report, one moment...",
          '"%PS%" -NoProfile -ExecutionPolicy Bypass -File "%~dp0' + BUGREPORT_PS1 + '"',
          "echo.",
          "pause",
          "exit /b 0"]
    return "\r\n".join(L) + "\r\n"


def bugreport_ps_text():
    """make_bug_report.ps1 (ASCII, CRLF)"""
    return "\r\n".join(BUGREPORT_PS.rstrip("\n").split("\n")) + "\r\n"


def _write_bat(path, text):
    enc = "utf-8" if not text.isascii() else "ascii"
    tmp = path + ".tmp"       # (s178 S3) never leave a half-written launcher behind
    with open(tmp, "wb") as f:
        f.write(text.encode(enc))
    os.replace(tmp, path)


def _bat_value(path, name):
    """the value of a `set NAME=...` / `set "NAME=..."` line of a launcher ("" = no file, no line, empty)"""
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            t = f.read()
    except OSError:
        return ""
    # (s178 S3) tolerant: set PEERS=a:7790 / set "PEERS=a:7790" / extra spaces / a trailing "& rem ..." (rem lines never match)
    # (s292 review M1) the quoted form is read up to its closing quote: cmd keeps a & ( ) ^ inside it, so a hand-typed
    # set "ROOMKEY=tom & jerry 1999" survives a re-install / update whole. The unquoted form still stops at & (cmd's own rule)
    m = re.search(r'^[ \t]*set[ \t]+(?:"[ \t]*%s[ \t]*=([^"\r\n]*)|[ \t]*%s[ \t]*=([^"\r\n&]*))' % (name, name), t, re.M | re.I)
    if not m:
        return ""
    return (m.group(1) if m.group(1) is not None else m.group(2)).strip()


def _kept_peers(path):
    return _bat_value(path, "PEERS") or PLACEHOLDER


def _kept_key(path):
    """(s292 mp1b) the room key on the launcher's ROOMKEY line ("" = none)"""
    return _bat_value(path, "ROOMKEY")


def _kept_name(path):
    """(neon s304-7) optional player display name on the launcher's PLAYERNAME line ("" = use PC username)"""
    return _bat_value(path, "PLAYERNAME")


def _kept_port(path):
    """(neon s304-7) local UDP port on the launcher's NETPORT line (default NET_PORT = 7790)"""
    raw = _bat_value(path, "NETPORT")
    p, err = check_port(raw)
    return p if not err else NET_PORT


def check_name(name):
    """(neon s304-7) optional display name (1..15 safe chars; "" = PC username). -> (cleaned, error_or_empty)"""
    s = (name or "").strip()
    if not s:
        return "", ""
    if len(s) > NAME_MAX or not NAME_CHARS.fullmatch(s):
        return s, "Your name can be 1 to %d letters, numbers, spaces, dots, dashes or _." % NAME_MAX
    return s, ""


def check_port(port):
    """(neon s304-7) optional local UDP port (1024..65535; empty/None = 7790). -> (int port, error_or_empty)"""
    if port is None:
        return NET_PORT, ""
    if isinstance(port, bool):
        return NET_PORT, "Port must be between %d and %d (default %d)." % (PORT_MIN, PORT_MAX, NET_PORT)
    s = str(port).strip()
    if not s:
        return NET_PORT, ""
    if not re.fullmatch(r"\d{1,5}", s):
        return NET_PORT, "Port must be between %d and %d (default %d)." % (PORT_MIN, PORT_MAX, NET_PORT)
    v = int(s)
    if not PORT_MIN <= v <= PORT_MAX:
        return NET_PORT, "Port must be between %d and %d (default %d)." % (PORT_MIN, PORT_MAX, NET_PORT)
    return v, ""


def _valid_hostname(host):
    """(neon s304-7) same hostname rules as runtime/sora_net_sock.h nsock_resolve_host_:
    1..253 of [A-Za-z0-9.-], no leading . or -, no trailing -, no .., at least one char outside [0-9.]."""
    if not host or len(host) > 253 or not HOST_CHARS.fullmatch(host):
        return False
    if host[0] in ".-" or host[-1] == "-" or ".." in host:
        return False
    return any(c not in "0123456789." for c in host)


# ---- (s292 mp1b, neon s304-7) the installer's "Invite friends" box: parse / check / keep
def parse_friends(text, mine=()):
    """the box's text (one address a line; commas, spaces and ; also split) -> (["host_or_ip:port", ...], [plain-words problems]).
    Accepts IPv4 literals (100.x.y.z[:port]) and Tailscale MagicDNS names (tyler-pc / x.ts.net[:port], matching
    runtime/sora_net_sock.h nsock_parse_addr); :7790 added when there is no port; repeats dropped; at most MAX_FRIENDS.
    mine = this PC's own addresses/names (refused: they are not a friend's)"""
    out, bad = [], []
    seen_low = set()
    mine_low = {"localhost", "localhost.localdomain"}
    pc_name = (os.environ.get("COMPUTERNAME") or "").strip().rstrip(".").lower()
    if pc_name:
        mine_low.add(pc_name)
    mine_low.update(str(x).strip().rstrip(".").lower() for x in (mine or ()) if x)
    for it in re.split(r"[\s,;]+", text or ""):
        if not it:
            continue
        show = it if len(it) <= 40 else it[:37] + "..."
        if it.count(":") > 1 or it.startswith("["):
            bad.append("%s: IPv6 addresses do not work yet. Use the 100.x.y.z address or Tailscale name." % show)
            continue
        host, port_s = (it.split(":", 1) if ":" in it else (it, ""))
        if ":" in it:
            if not re.fullmatch(r"\d{1,5}", port_s):
                bad.append("%s: the port after : must be 1 to 65535 (Legend of Kairi uses 7790)." % show)
                continue
            port = int(port_s)
            if not 1 <= port <= 65535:
                bad.append("%s: the port after : must be 1 to 65535 (Legend of Kairi uses 7790)." % show)
                continue
        else:
            port = NET_PORT
        m = re.fullmatch(r"(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})", host)
        if m:
            o = [int(x) for x in m.groups()]
            if any(x > 255 for x in o):
                bad.append("%s is not an address: each part is 0 to 255." % show)
                continue
            ip = "%d.%d.%d.%d" % tuple(o)
            if o[0] in (0, 127) or o[0] >= 224:
                bad.append("%s is not a friend's address%s." % (show, " (127.x is this PC itself)" if o[0] == 127 else ""))
                continue
            if ip.lower() in mine_low:
                bad.append("%s is this PC's own address. Put your FRIENDS' addresses here, and send them yours." % ip)
                continue
            target = ip
        elif _valid_hostname(host):
            if host.rstrip(".").lower() in mine_low:
                bad.append("%s is this PC's own address. Put your FRIENDS' addresses here, and send them yours." % host)
                continue
            target = host
        else:
            bad.append('"%s" is not a Tailscale name (like tyler-pc) or IPv4 address (like 100.101.102.103[:7790]).' % show)
            continue
        a = "%s:%d" % (target, port)
        low = a.lower()
        if low not in seen_low:
            seen_low.add(low)
            out.append(a)
    if len(out) > MAX_FRIENDS:
        bad.append("At most %d friends (4 players in all): you put in %d." % (MAX_FRIENDS, len(out)))
    return out, bad


def check_key(key):
    """-> (the key, trimmed, as the game uses it; a problem in plain words or "")"""
    k = (key or "").strip()
    if not k:
        return "", "A room key is needed: the same secret words for everybody who plays together. Press Make one."
    if len(k) < KEY_MIN:
        return k, "The room key is too short: at least %d letters or numbers. Press Make one." % KEY_MIN
    if len(k) > KEY_MAX:
        return k, "The room key is too long: at most %d letters or numbers." % KEY_MAX
    if not KEY_CHARS.fullmatch(k):
        return k, "The room key can have letters, numbers, spaces, dots, dashes and _ only."
    return k, ""


def key_warning(key):
    """the plain-words warning for a key that passes check_key but is shorter than KEY_WARN, else ""  (saving still works)"""
    k, bad = check_key(key)
    return KEY_WARN_TEXT if k and not bad and len(k) < KEY_WARN else ""


def make_room_key():
    """a new room key: kairi-xxxx-xxxx-xxxx (12 random letters / digits, about 59 bits; no i l o 0 1)"""
    import secrets
    return "kairi-" + "-".join("".join(secrets.choice(KEY_ALPHABET) for _ in range(4)) for _ in range(3))


def clean_saved(peers, key):
    """(s292 review L2) the box's values as kept in choices.json, checked again before they can reach a launcher: peers through
    parse_friends, key through check_key; a value that does not pass is dropped (""). -> (peers "a:7790,b:7790" or "", key or "")"""
    p = peers if isinstance(peers, str) else ""
    k = key if isinstance(key, str) else ""
    out, bad = parse_friends(p) if len(p) <= 4000 else ([], ["too long"])
    p = ",".join(out) if out and not bad else ""
    k, kbad = check_key(k) if len(k) <= 400 else ("", "too long")
    return p, (k if k and not kbad else "")


def clean_settings(fr):
    """(neon s304-7) validate all 4 saved Invite friends fields from choices.json -> {"peers", "key", "name", "port"}."""
    d = fr if isinstance(fr, dict) else {}
    p, k = clean_saved(d.get("peers") or "", d.get("key") or "")
    nm_raw = d.get("name") if isinstance(d.get("name"), str) else ""
    nm, nbad = check_name(nm_raw) if len(nm_raw) <= 64 else ("", "too long")
    pt, pbad = check_port(d.get("port"))
    return {"peers": p, "key": k, "name": "" if nbad else nm, "port": NET_PORT if pbad else pt}


def multi_values(root, friends=None):
    """(s292 mp1b) -> (peers or PLACEHOLDER, key or "") (kept 2-tuple for callers/tests; see multi_settings for name+port)."""
    s = multi_settings(root, friends)
    return s["peers"], s["key"]


def _bat_has_var(path, name):
    """(neon s304-9 #22) True when the launcher file has a `set NAME=...` / `set "NAME=..."` line (even if empty)."""
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            t = f.read()
    except OSError:
        return False
    return bool(re.search(r'(?im)^[ \t]*set[ \t]+"?[ \t]*%s[ \t]*=' % name, t))


def multi_settings(root, friends=None):
    """(neon s304-7, s304-8 #17, s304-9 #22) full PEERS / ROOMKEY / PLAYERNAME / NETPORT for the Multiplayer launcher:
    reads the .bat (a hand edit counts; when the .bat HAS the PLAYERNAME / NETPORT line, its value wins so a hand-cleared
    value stays cleared; a missing line on an older launcher falls back to choices.json), else work/removed backup when
    switching back from solo, else saved choices.json (friends with now=True always wins)."""
    bat = os.path.join(root, MULTI)
    bak = os.path.join(root, *REMOVED_DIR, MULTI + ".txt")
    has_bat = os.path.isfile(bat)
    src = bat if has_bat else bak
    peers, key = _kept_peers(bat), _kept_key(bat)
    name, port = _kept_name(src), _kept_port(src)
    if peers == PLACEHOLDER and not has_bat:   # (s293 review F2) like the key: a cleared box stays cleared
        peers = _kept_peers(bak)
    if not key and not has_bat:   # (s293 twopkg) back from the single-player download: its moved-aside launcher's key
        key = _kept_key(bak)
    f = friends or {}
    cs = clean_settings(f)     # (s292 review L2) never an unchecked value into the .bat
    if f.get("now"):
        peers, key, name, port = cs["peers"] or PLACEHOLDER, cs["key"], cs["name"], cs["port"]
    else:
        peers = peers if peers != PLACEHOLDER else (cs["peers"] or PLACEHOLDER)
        key = key or cs["key"]
        if not has_bat or not _bat_has_var(bat, "PLAYERNAME"):
            name = name or cs["name"]
        if (not has_bat or not _bat_has_var(bat, "NETPORT")) and port == NET_PORT and cs["port"] != NET_PORT:
            port = cs["port"]
    return {"peers": peers, "key": key, "name": name, "port": port}


def multi_lines_there(path):
    """(s292 review L4) the launcher has both lines set_multi_values edits (False: no file, or an older release's launcher)"""
    try:
        with open(path, "rb") as f:
            t = f.read().decode("utf-8", "replace")
    except OSError:
        return False
    return all(re.search(r'(?im)^[ \t]*set[ \t]+"?[ \t]*%s[ \t]*=' % n, t) for n in ("PEERS", "ROOMKEY"))


def set_multi_values(path, peers, key, name=None, port=None, detail=False):
    """(s292 mp1b, neon s304-7, s304-8 #16) the box's Save on an installed Multiplayer launcher: updates PEERS and ROOMKEY
    (required) and, when those lines are present in the launcher, PLAYERNAME and NETPORT (NETPORT left empty when 7790).
    -> True when written (or (ok, note) when detail=True; note is FRIENDS_NAME_PORT_LATER on an older launcher missing
    PLAYERNAME or NETPORT)."""
    try:
        with open(path, "rb") as f:
            t = f.read().decode("utf-8")
    except (OSError, UnicodeDecodeError):
        return (False, "") if detail else False
    n = 0
    for var, v in (("PEERS", peers or PLACEHOLDER), ("ROOMKEY", key or "")):
        t, k = re.subn(r'(?im)^[ \t]*set[ \t]+"?[ \t]*%s[ \t]*=[^\r\n]*' % var, lambda m, var=var, v=v: 'set "%s=%s"' % (var, v), t, count=1)
        n += k
    if n != 2:
        return (False, "") if detail else False
    missing_extra = False
    if name is not None:
        t, kn = re.subn(r'(?im)^[ \t]*set[ \t]+"?[ \t]*PLAYERNAME[ \t]*=[^\r\n]*', lambda m, v=name: 'set "PLAYERNAME=%s"' % v, t, count=1)
        if kn == 0 and name != "":
            missing_extra = True
    if port is not None:
        pstr = str(port) if isinstance(port, int) and PORT_MIN <= port <= PORT_MAX and port != NET_PORT else ""
        t, kp = re.subn(r'(?im)^[ \t]*set[ \t]+"?[ \t]*NETPORT[ \t]*=[^\r\n]*', lambda m, v=pstr: 'set "NETPORT=%s"' % v, t, count=1)
        if kp == 0 and pstr != "":
            missing_extra = True
    try:        # (s292 review L4) a read-only / locked launcher: False (the callers say so), never an exception, no .tmp left
        _write_bat(path, t)
    except OSError:
        try:
            os.remove(path + ".tmp")
        except OSError:
            pass
        return (False, "") if detail else False
    note = FRIENDS_NAME_PORT_LATER if missing_extra else ""
    return (True, note) if detail else True


def my_addresses(run=None, hostaddrs=None):
    """(s292 mp1b, neon s304-7) this PC's own IPv4 addresses + Tailscale MagicDNS name for the box ("send these to your friends"),
    read-only without admin and without opening a socket (never installs or starts Tailscale): `tailscale ip -4` + `tailscale status --json`
    (if tailscale.exe is installed; 4 s timeout each) + local host IPv4s.
    -> {"tailscale": [...], "ts_name": "...", "lan": [...]}"""
    ts, lan = [], []
    ts_name = ""
    cand = []
    if run is None and sys.platform == "win32":
        run = subprocess.run
    exe = ""
    for base in (os.environ.get("ProgramFiles"), os.environ.get("ProgramFiles(x86)"), os.environ.get("LOCALAPPDATA")):
        if base and os.path.isfile(os.path.join(base, "Tailscale", "tailscale.exe")):
            exe = os.path.join(base, "Tailscale", "tailscale.exe")
            break
    if run and exe:
        kw = {"capture_output": True, "timeout": 4, "stdin": subprocess.DEVNULL,
              "creationflags": getattr(subprocess, "CREATE_NO_WINDOW", 0)}
        try:
            r = run([exe, "ip", "-4"], **kw)
            cand += (r.stdout or b"").decode("ascii", "replace").split()
        except Exception:  # noqa: BLE001 - (s292 review L1) any failure = no Tailscale line, never a box that does not open
            pass
        try:
            r2 = run([exe, "status", "--json"], **kw)
            if getattr(r2, "returncode", 1) == 0 and getattr(r2, "stdout", None):
                st = json.loads(r2.stdout.decode("utf-8", "replace"))
                me = st.get("Self") if isinstance(st, dict) else None
                if isinstance(me, dict):
                    dns = str(me.get("DNSName") or "").strip().rstrip(".")
                    hn = str(me.get("HostName") or "").strip().rstrip(".")
                    pick = dns or hn
                    if _valid_hostname(pick):
                        ts_name = pick
        except Exception:  # noqa: BLE001 - read-only best effort
            pass
    if hostaddrs is None:
        try:
            import socket
            hostaddrs = [a[4][0] for a in socket.getaddrinfo(socket.gethostname(), None, socket.AF_INET)]
        except Exception:  # noqa: BLE001 - (s292 review L1) e.g. UnicodeError on an odd PC name: no LAN line, the box still opens
            hostaddrs = []
    cand += list(hostaddrs)
    for a in cand:
        m = re.fullmatch(r"(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})", a.strip())
        if not m:
            continue
        o = [int(x) for x in m.groups()]
        ip = "%d.%d.%d.%d" % tuple(o)
        if o[0] == 100 and 64 <= o[1] <= 127:
            if ip not in ts:
                ts.append(ip)
        elif o[0] == 10 or (o[0] == 172 and 16 <= o[1] <= 31) or (o[0] == 192 and o[1] == 168):
            if ip not in lan:
                lan.append(ip)
    return {"tailscale": ts, "ts_name": ts_name, "lan": lan}


def clear_build_id(root):
    """(s183) an install / update is starting: the data is not known good any more, so the launchers must refuse until it finished"""
    try:
        os.remove(os.path.join(root, "data", BUILD_ID_FILE))
    except OSError:
        pass


def write_build_id(root, release, log=print):
    """(s183) verify passed: data/BUILD_ID = the manifest's data.build_id (what the launchers compare with <root>/manifest.json)"""
    bid = ""
    for m in (os.path.join(root, "manifest.json"), os.path.join(release, "manifest.json")):
        try:
            with open(m, encoding="utf-8") as f:
                bid = str(json.load(f).get("data", {}).get("build_id") or "")
        except (OSError, ValueError, AttributeError):
            bid = ""
        if bid:
            break
    if not re.fullmatch(r"[0-9A-Za-z_.-]+", bid):
        log("[game] no usable data build id in manifest.json: the launchers skip the version check")
        return ""
    os.makedirs(os.path.join(root, "data"), exist_ok=True)
    with open(os.path.join(root, "data", BUILD_ID_FILE), "w", newline="") as f:
        f.write(bid + "\r\n")
    log("[game] data build id %s" % bid)
    return bid


# (s185) Windows shortcuts with the Legend of Kairi icon next to the launchers (and, only when the player asks, on the Desktop).
# The .lnk files start the .bat files above (the friend's address still lives in the Multiplayer .bat). Window style: NORMAL, not
# minimized: a launcher that stops on a pre-check ("files are incomplete", "put your friend's address here", "already running") shows
# its message and waits for a key; when the checks pass it hands over with `start /min` and closes at once, so the console only flashes.
# (s223) single player had no Multiplayer shortcut; (s292 mp1b) it is back with the Multiplayer launcher
SHORTCUTS = (("Legend of Kairi.lnk", SOLO, "Play Legend of Kairi on your own"),
             ("Legend of Kairi Multiplayer.lnk", MULTI, "Play Legend of Kairi with friends"))
OLD_MULTI_LNK = "Legend of Kairi Multiplayer.lnk"     # (s223) 0.1.4's (the same name as the new one)
DESKTOP_LNK = SHORTCUTS[0][0]
ICON_REL = ("tools", "installer", "host", "kairi.ico")     # our own heart-in-stained-glass icon (also the window program's); ships in tools/
SHORTCUT_PS1 = os.path.join(HERE, "shortcut.ps1")
POWERSHELL = os.path.join(os.environ.get("SystemRoot", r"C:\Windows"), "System32", "WindowsPowerShell", "v1.0", "powershell.exe")


def shortcut_icon(root):
    p = os.path.join(root, *ICON_REL)
    return p if os.path.isfile(p) else ""


def make_shortcut(folder, name, target, workdir, icon="", desc=""):
    """one .lnk via shortcut.ps1 (WScript.Shell). folder "" = the player's real Desktop (resolved by the shell). Every path travels in
    the environment, nothing is pasted into a command. -> the written path; raises RuntimeError (one line) when it could not."""
    if sys.platform != "win32":
        raise RuntimeError("shortcuts are made on Windows only")
    sysroot = os.environ.get("SystemRoot", r"C:\Windows")
    env = {k: v for k, v in os.environ.items() if not k.upper().startswith(("PYTHON", "KAIRI_LNK_"))}
    env["PATH"] = os.pathsep.join([os.path.join(sysroot, "System32"), sysroot, os.path.join(sysroot, "System32", "WindowsPowerShell", "v1.0")])
    env.update({"KAIRI_LNK_DIR": os.path.normpath(folder) if folder else "", "KAIRI_LNK_NAME": name, "KAIRI_LNK_TARGET": os.path.normpath(target),
                "KAIRI_LNK_WD": os.path.normpath(workdir), "KAIRI_LNK_ICON": os.path.normpath(icon) if icon else "", "KAIRI_LNK_DESC": desc})
    try:
        r = subprocess.run([POWERSHELL, "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File", SHORTCUT_PS1],
                           env=env, cwd=sysroot, stdin=subprocess.DEVNULL, capture_output=True, timeout=60,
                           creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    except (OSError, subprocess.SubprocessError) as e:
        raise RuntimeError("PowerShell did not run (%s)" % e)
    out = r.stdout.decode("utf-8", "replace").strip()
    if r.returncode or not out:
        err = r.stderr.decode("mbcs" if sys.platform == "win32" else "utf-8", "replace").strip().splitlines()
        raise RuntimeError((err[-1] if err else "exit %d" % r.returncode)[:300])
    return out


def install_shortcuts(root, log=print, multi=True):
    """the shortcut in the install folder; a failure is logged (one line) and never stops the install. -> the paths made
    (s293 twopkg) multi False (the single-player download): the Solo one only, as 0.2.5"""
    made = []
    icon = shortcut_icon(root)
    for name, bat, desc in (SHORTCUTS if multi else SHORTCUTS[:1]):
        try:
            made.append(make_shortcut(root, name, os.path.join(root, bat), root, icon, desc))
        except RuntimeError as e:
            log("[game] could not make the shortcut %s (%s): start %s instead" % (name, e, bat))
    if made:
        log("[game] shortcuts: %s" % ", ".join(os.path.basename(p) for p in made))
    return made


def desktop_shortcut(root, desktop=""):
    """(s185) the done screen's "Add a desktop shortcut": "Legend of Kairi.lnk" on the Desktop -> the solo launcher of <root>.
    desktop "" = the real one (tests pass a folder). -> the path; raises RuntimeError in plain words."""
    bat = os.path.join(root, SOLO)
    if not os.path.isfile(bat):
        raise RuntimeError("%s was not found in:\n%s" % (SOLO, root))
    try:
        return make_shortcut(desktop, DESKTOP_LNK, bat, root, shortcut_icon(root), SHORTCUTS[0][2])
    except RuntimeError as e:
        raise RuntimeError("Could not add the shortcut to your desktop (%s). You can start the game from the folder instead." % e)


def write_game_id(root, release, sw_dir, log=print):
    """(s223) data/GAME_ID = the id of the game code in the Savage Wind folder, when this release's savagewind.exe carries it
    (else the install stops: the game would not load that code). -> the id ('' = none to check: no game code id file)"""
    import swsetup
    gid = swsetup.game_id(sw_dir)
    p = os.path.join(root, "data", GAME_ID_FILE)
    if not gid:
        log("[game] no game code id in %s: the launcher skips that check" % sw_dir)
        try:
            os.remove(p)
        except OSError:
            pass
        return ""
    if not swsetup.exe_has_id(os.path.join(release, "bin", "savagewind.exe"), gid):
        raise RuntimeError("Savage Wind's game code in %s (%s) is not the one this Legend of Kairi was made for. Run the installer "
                           "again." % (sw_dir, gid))
    os.makedirs(os.path.join(root, "data"), exist_ok=True)
    with open(p, "w", newline="") as f:
        f.write(gid + "\r\n")
    log("[game] game code id %s" % gid)
    return gid


def remove_old_multiplayer(root, log=print):
    """(s292 mp1b: no longer called, the Multiplayer launcher is back; its PEERS line is read from the copy below) (s223) single player release: 0.1.4's "Play Legend of Kairi Multiplayer.bat" + its .lnk go. The .bat is kept as text under
    work/removed (it holds the friend's address, for going back to 0.1.4), never as a .bat. -> the removed names"""
    gone = []
    bat = os.path.join(root, MULTI)
    if os.path.isfile(bat):
        keep = os.path.join(root, *REMOVED_DIR)
        os.makedirs(keep, exist_ok=True)
        shutil.copy2(bat, os.path.join(keep, MULTI + ".txt"))
        os.remove(bat)
        gone.append(MULTI)
    lnk = os.path.join(root, OLD_MULTI_LNK)
    if os.path.isfile(lnk):
        os.remove(lnk)
        gone.append(OLD_MULTI_LNK)
    if gone:
        log("[game] removed %s (this is the single-player download, with no multiplayer: for co-op install the multiplayer download; a copy of "
            "the old launcher, with your friends + room key, is in %s)" % (", ".join(gone), os.path.join(*REMOVED_DIR)))
    return gone


# (s241) "AMD test 1 - 4b" (GitHub issue 2, sent by DM: sb/s231 - s239 pkg): the fix is in this release, so their files leave the install
# folder. Exact names only, never a wildcard (a player's own "AMD test notes.txt" stays); logs/ (the "amdtest* run N.log" copies) stays.
AMD_LAUNCHERS = ("AMD test 2 - A (depth view).bat", "AMD test 2 - B (second view).bat", "AMD test 2 - C (guard on).bat",
                 "AMD test 2 - D (depth copy on).bat", "AMD test 3 - A (fix try 1).bat", "AMD test 3 - B (fix try 2).bat",
                 "AMD test 3 - C (fix try 3).bat", "AMD test 3 - D (fix try 4).bat", "AMD test 3 - E (guard on).bat",
                 "AMD test 4a - A (fix try 5).bat", "AMD test 4a - DBG (colour bands).bat", "AMD test 4a - E (guard on).bat")
AMD_4B = ("AMD test 4b - F (own set per draw).bat", "AMD test 4b - F DBG (colour bands).bat")
AMD_KIT = ("Install AMD test.bat", "Undo AMD test.bat", "Install AMD test 2.bat", "Undo AMD test 2.bat", "Install AMD test 3.bat",
           "Undo AMD test 3.bat", "Install AMD test 4a.bat", "Undo AMD test 4a.bat", "amdtest.ps1", "amdtest2.ps1", "amdtest3.ps1", "amdtest4a.ps1")
# made at run time: 4b's copy of the Play launcher + its live file; Copy-In's temp names (a run stopped half way)
AMD_FILES = AMD_LAUNCHERS + AMD_4B + AMD_KIT + ("AMD test 4b - play copy.bat", "amdtest4b_live.txt") + tuple(
    n + ".amdtest-new" for n in AMD_LAUNCHERS + ("manifest.json", "bin/savagewind.exe", "bin/sora_mod.dll"))
AMD_BACKUP = "AMD test backup (original 0.1.8 files)"   # always goes: "Undo AMD test 4a.bat" would put 0.1.8's exe + DLL back from it
AMD_DIRS = tuple("Legend of Kairi AMD test %s" % t for t in ("1", "2", "3", "4a", "4b"))     # a test zip extracted INTO the install folder
AMD_README = "Legend of Kairi - AMD test"     # the first line of every test's "READ ME.txt"
# (s242) the downloads' own names (sb/s231 - s239 out/, all five read): "<name>.zip" saved into the install folder, and the folder
# "<name>/" that Windows "Extract All" makes around the zip's one top folder ("<name>/Legend of Kairi AMD test <n>/")
AMD_ZIPS = tuple(("Legend-of-Kairi-0.1.8-AMD-test-%s" % t, "Legend of Kairi AMD test %s" % t) for t in ("1", "2", "3", "4a", "4b"))


def _amd_rm(p, carry=False):
    """(s241) p goes: a link / junction itself (never followed), a folder with all in it, read-only files too. Raises OSError.
    carry (s242, the backup folder only): a file that will not go does not stop the rest of its folder (so a part-deleted backup has
    no exe AND no DLL left); the first error is raised at the end. Without it the first failure stops, so a shape-checked folder
    keeps its READ ME / manifest and is found again by the next run."""
    from update import is_reparse
    if is_reparse(p):
        try:
            os.remove(p)
        except OSError:
            os.rmdir(p)
        return
    if os.path.isdir(p):
        bad = None
        for n in os.listdir(p):
            try:
                _amd_rm(os.path.join(p, n), carry)
            except OSError as e:
                if not carry:
                    raise
                bad = bad or e
        if bad:
            raise bad
        try:
            os.rmdir(p)
        except PermissionError:
            os.chmod(p, stat.S_IWRITE)
            os.rmdir(p)
        return
    try:
        os.remove(p)
    except PermissionError:
        os.chmod(p, stat.S_IWRITE)
        os.remove(p)


def _amd_readme(p):
    """(s241) True when p is a plain file whose first line says it is a test's READ ME"""
    from update import is_reparse
    try:
        if is_reparse(p) or not os.path.isfile(p):
            return False
        with open(p, encoding="utf-8-sig", errors="replace") as f:
            return f.readline(200).startswith(AMD_README)
    except OSError:
        return False


def _amd_payload(p):
    """(s241) True when folder p is exactly a test zip's files/: manifest.json of an AMD test build ("source_commit": "AMD test ..."),
    bin/ = savagewind.exe (+ sora_mod.dll), launchers/ = test launchers only, orig/ = manifest.json only; plain files, no link anywhere"""
    from update import is_reparse
    try:
        if is_reparse(p) or not os.path.isdir(p):
            return False
        top = set(os.listdir(p))
        if not top <= {"bin", "launchers", "manifest.json", "orig"} or not {"bin", "manifest.json"} <= top:
            return False
        m = os.path.join(p, "manifest.json")
        if is_reparse(m) or not os.path.isfile(m):
            return False
        with open(m, encoding="utf-8") as f:
            j = json.load(f)
        if j.get("release") != "Legend of Kairi" or not str(j.get("source_commit", "")).startswith("AMD test "):
            return False
        for d, ok, need in (("bin", {"savagewind.exe", "sora_mod.dll"}, "savagewind.exe"), ("launchers", set(AMD_LAUNCHERS), None),
                            ("orig", {"manifest.json"}, None)):
            q = os.path.join(p, d)
            if d not in top:
                continue
            if is_reparse(q) or not os.path.isdir(q):
                return False
            names = os.listdir(q)
            if not set(names) <= ok or (need and need not in names):
                return False
            if any(is_reparse(os.path.join(q, n)) or not os.path.isfile(os.path.join(q, n)) for n in names):
                return False
        return True
    except (OSError, ValueError, AttributeError):
        return False


def _amd_folder(p):
    """(s241) True when p is an extracted "Legend of Kairi AMD test <n>" folder and nothing else: its READ ME.txt says so, every entry is
    a test zip's own name (plain files), files/ (if there) is a test payload"""
    from update import is_reparse
    try:
        if is_reparse(p) or not os.path.isdir(p) or not _amd_readme(os.path.join(p, "READ ME.txt")):
            return False
        for n in os.listdir(p):
            q = os.path.join(p, n)
            if n == "files":
                if not _amd_payload(q):
                    return False
            elif n not in AMD_KIT + AMD_4B + ("READ ME.txt",) or is_reparse(q) or not os.path.isfile(q):
                return False
        return True
    except OSError:
        return False


def _amd_wrap(p, inner):
    """(s242) True when p is the folder "Extract All" made from a test zip: nothing in it but the zip's top folder, and that one is ours"""
    from update import is_reparse
    try:
        return not is_reparse(p) and os.path.isdir(p) and os.listdir(p) == [inner] and _amd_folder(os.path.join(p, inner))
    except OSError:
        return False


def _amd_zip(p, inner):
    """(s242) True when p is a test's download itself: a plain zip file whose every entry sits under the test's top folder"""
    import zipfile
    from update import is_reparse
    try:
        if is_reparse(p) or not os.path.isfile(p) or not zipfile.is_zipfile(p):
            return False
        with zipfile.ZipFile(p) as z:
            names = z.namelist()
        ours = AMD_KIT + AMD_4B + ("READ ME.txt", "files", "")      # the second path part: a test zip's own names only ("" = the folder entry)
        return bool(names) and all(n.startswith(inner + "/") and n.split("/")[1] in ours for n in names)
    except Exception:  # noqa: BLE001 - a file that is not a readable zip of ours stays
        return False


def remove_amd_tests(root, log=print):
    """(s241) the AMD test 1 - 4b files leave <root> (top level only, exact names; the backup folder always; an extracted test folder,
    a loose files/ payload and a "READ ME.txt" only when their shape proves they are ours; (s242) the same for a test's download
    "Legend-of-Kairi-0.1.8-AMD-test-<n>.zip" and the folder of that name "Extract All" makes). Never raises: a file that cannot be removed
    (in use) is one log line. Safe on a fresh install, on Melty installs and twice in a row. -> the removed names"""
    gone = []
    try:
        from update import is_reparse
        root = os.path.abspath(root)
        if not os.path.isdir(root):
            return gone
        binlink = is_reparse(os.path.join(root, "bin"))      # the two bin/ temp names: never through a bin/ link
        # the backup first: once it is gone, an Undo left behind has nothing to put back
        todo = [n for n in (AMD_BACKUP,) + AMD_FILES if os.path.lexists(os.path.join(root, n)) and not (binlink and "/" in n)]
        todo +=[n for n in AMD_DIRS if _amd_folder(os.path.join(root, n))]
        todo +=[w for w, inner in AMD_ZIPS if _amd_wrap(os.path.join(root, w), inner)]
        todo +=[w + ".zip" for w, inner in AMD_ZIPS if _amd_zip(os.path.join(root, w + ".zip"), inner)]
        if _amd_readme(os.path.join(root, "READ ME.txt")):
            todo.append("READ ME.txt")
        files = os.path.join(root, "files")
        if _amd_payload(files):
            todo.append("files")
        elif os.path.lexists(files):
            log("[game] kept the folder \"files\" (it does not look like an AMD test download)")
        for n in todo:
            try:
                _amd_rm(os.path.join(root, n), carry=n == AMD_BACKUP)
                gone.append(n)
            except Exception as e:  # noqa: BLE001 - never fails the install
                log("[game] could not remove %s (%s): delete it by hand" % (n, getattr(e, "strerror", None) or e))
        if gone:
            log("[game] removed %d AMD test files (the fix is in this release): %s" % (len(gone), ", ".join(gone)))
    except Exception as e:  # noqa: BLE001 - never fails the install
        log("[game] could not check for AMD test files (%s)" % e)
    return gone


def install_game_side(root, sw_dir, log=print, release=RELEASE, friends=None):
    """-> {"solo": path, "multi": path, "bin": path, ...}. Raises RuntimeError with a plain-words message. (s223) single player:
    the Multiplayer launcher was neither written nor kept; (s292 mp1b) it is written again, with the friends' addresses + the room
    key kept (multi_values; friends = the installer box's saved values)."""
    root = os.path.abspath(root)
    src, dst = os.path.join(release, "bin"), os.path.join(root, "bin")
    man = os.path.join(release, "manifest.json")
    want = None
    version = ""
    multi = False      # (s293 twopkg) no manifest / no "multiplayer" key = the single-player download
    if os.path.isfile(man):
        with open(man, encoding="utf-8") as f:
            mj = json.load(f)
        want = mj.get("bin")
        version = str(mj.get("version") or "")
        multi = pkgkind.is_multi(mj)
    if not os.path.isdir(src):
        raise RuntimeError("The game program folder (bin) is missing from this download. Download Legend of Kairi again.")
    names = sorted(want) if want else sorted(n for n in os.listdir(src) if os.path.isfile(os.path.join(src, n)))
    for n in NEEDED:
        if n not in names or not os.path.isfile(os.path.join(src, n)):
            raise RuntimeError("%s is missing from this download. Download Legend of Kairi again." % n)
    nsigned = 0
    for n in names:
        p = os.path.join(src, n)
        if not os.path.isfile(p):
            raise RuntimeError("%s is missing from this download. Download Legend of Kairi again." % n)
        how = pesig.matches(p, want[n]["sha256"], want[n]["size"]) if want else "unsigned"
        if not how:
            raise RuntimeError("%s is damaged (it does not match the release). Download Legend of Kairi again." % n)
        if how == "signed":
            nsigned += 1
    log("[game] %d program files checked%s" % (len(names), " (%d with a signature added)" % nsigned if nsigned else ""))
    if os.path.normcase(os.path.realpath(src)) != os.path.normcase(os.path.realpath(dst)):
        os.makedirs(dst, exist_ok=True)
        for n in names:
            tmp = os.path.join(dst, n + ".new")
            os.makedirs(os.path.dirname(tmp), exist_ok=True)   # (s227) "colour-luts/x.cube": savagewind.exe looks beside itself
            try:
                shutil.copy2(os.path.join(src, n), tmp)
                os.replace(tmp, os.path.join(dst, n))
            except PermissionError:
                raise RuntimeError("Could not replace %s: the game is still running. Close Savage Wind and run the installer again." % n)
        log("[game] copied to %s" % dst)
    else:
        log("[game] program files are already in %s" % dst)
    if not os.path.isdir(sw_dir):
        raise RuntimeError("The Savage Wind folder %s is gone. Choose it again." % sw_dir)
    solo = os.path.join(root, SOLO)
    write_game_id(root, release, sw_dir, log)
    _write_bat(solo, launcher_text(False, sw_dir))
    if not multi:   # (s293 twopkg) the single-player download: exactly 0.2.5's game side (no Multiplayer launcher, one shortcut)
        removed = remove_old_multiplayer(root, log)
        amd = remove_amd_tests(root, log)      # (s241)
        bug = os.path.join(root, BUGREPORT)
        _write_bat(bug, bugreport_text(sw_dir))
        _write_bat(os.path.join(root, BUGREPORT_PS1), bugreport_ps_text())
        log("[game] launchers: %s, %s (+ %s)" % (SOLO, BUGREPORT, BUGREPORT_PS1))
        try:
            lnks = install_shortcuts(root, log, multi=False)
        except Exception as e:  # noqa: BLE001 - (s185) a shortcut is a nicety: it never fails the install
            log("[game] could not make the shortcuts (%s): start the .bat files instead" % e)
            lnks = []
        write_build_id(root, release, log)
        return {"solo": solo, "bugreport": bug, "bin": dst, "shortcuts": lnks, "removed": removed, "amd_removed": amd}
    # (s292 mp1b) the Multiplayer launcher again (replaces s223's remove_old_multiplayer). Its two player lines are kept; the log
    # says how many friends and whether a key is set, never the addresses or the key
    multi = os.path.join(root, MULTI)
    ms = multi_settings(root, friends)
    peers, key = ms["peers"], ms["key"]
    _write_bat(multi, launcher_text(True, sw_dir, peers, key, version, name=ms["name"], port=ms["port"]))
    nfr = 0 if peers == PLACEHOLDER else len([p for p in peers.split(",") if p.strip()])
    removed = []
    amd = remove_amd_tests(root, log)      # (s241)
    bug =os.path.join(root, BUGREPORT)
    _write_bat(bug, bugreport_text(sw_dir))
    _write_bat(os.path.join(root, BUGREPORT_PS1), bugreport_ps_text())
    log("[game] launchers: %s, %s (%d friend address(es), room key %s), %s (+ %s)" % (
        SOLO, MULTI, nfr, "set" if key else "not set yet", BUGREPORT, BUGREPORT_PS1))
    if key and check_key(key)[1]:   # (s292 review M1) a hand-typed key the box would refuse: kept as it is (never logged itself)
        log("[game] the room key in %s has unusual characters: kept as it is" % MULTI)
    try:
        lnks = install_shortcuts(root, log)
    except Exception as e:  # noqa: BLE001 - (s185) a shortcut is a nicety: it never fails the install
        log("[game] could not make the shortcuts (%s): start the .bat files instead" % e)
        lnks = []
    write_build_id(root, release, log)
    return {"solo": solo, "multi": multi, "friends": nfr, "key_set": bool(key), "peers_set": nfr > 0, "bugreport": bug, "bin": dst,
            "shortcuts": lnks, "removed": removed, "amd_removed": amd}
