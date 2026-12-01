"""(s293 twopkg) host test of the two GitHub downloads of one release (single player / multiplayer, pkgkind.py):
the names, the manifest key, the DLL kind check (udpnet_markers + mkzip.kind_mismatch), the game side of each download
(gameside.install_game_side: no Multiplayer launcher / one shortcut in the single-player one; switching there and back keeps
the friends + room key), and the installer's Invite friends API (refused in the single-player one).
No socket, no game, no PowerShell shortcut (POWERSHELL is pointed at a missing file: a shortcut failure only logs).
python tools/installer/test_twopkg.py"""
import json
import os
import shutil
import sys
import tempfile
import types

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gameside        # noqa: E402
import installer       # noqa: E402
import mkzip           # noqa: E402
import pkgkind         # noqa: E402
import udpnet_markers  # noqa: E402


def test_names():
    assert pkgkind.win_asset("0.3.0-alpha", False) == "Legend-of-Kairi-0.3.0-alpha.zip"      # = 0.2.x's name (old updaters take it)
    assert pkgkind.win_asset("0.3.0-alpha", True) == "Legend-of-Kairi-0.3.0-alpha-multiplayer.zip"
    assert pkgkind.linux_asset("0.3.0-alpha", False) == "Legend-of-Kairi-0.3.0-alpha-linux-x86_64.tar.gz"
    assert pkgkind.linux_asset("0.3.0-alpha", True) == "Legend-of-Kairi-0.3.0-alpha-linux-x86_64-multiplayer.tar.gz"
    assert pkgkind.zip_top("0.3.0-alpha", False) == "%s %s" % (mkzip.NAME, "0.3.0-alpha")     # mkzip's old top folder
    assert pkgkind.zip_top("0.3.0-alpha", True) == "Legend of Kairi 0.3.0-alpha Multiplayer"
    import re
    # the 0.2.x Deck update.sh takes only names that END in -linux-x86_64.tar.gz: never the multiplayer one
    old = re.compile(r"Legend-of-Kairi-[0-9A-Za-z.+-]+-linux-x86_64\.tar\.gz")
    assert old.fullmatch(pkgkind.linux_asset("0.3.0-alpha", False)) and not old.fullmatch(pkgkind.linux_asset("0.3.0-alpha", True))
    # the 0.2.x Windows selfupdate takes only exactly "Legend-of-Kairi-<v>.zip"
    assert pkgkind.win_asset("0.3.0-alpha", True) != "Legend-of-Kairi-%s.zip" % "0.3.0-alpha"
    for m, want in (({}, False), ({"multiplayer": True}, True), ({"multiplayer": "yes"}, False), ({"multiplayer": 1}, False), (None, False)):
        assert pkgkind.is_multi(m) is want, m
    print("OK   names + manifest key")


def test_markers(d):
    sp = os.path.join(d, "sp.dll")
    mp = os.path.join(d, "mp.dll")
    mix = os.path.join(d, "mix.dll")
    so = os.path.join(d, "mp.so")
    with open(sp, "wb") as f:
        f.write(b"MZ...KERNEL32.dll\0USER32.dll\0savagewind.exe\0[net] this build has no UDP multiplayer\0")
    with open(mp, "wb") as f:
        f.write(b"MZ...WS2_32.dll\0\0sendto\0\0recvfrom\0Noise_IXpsk2_25519_ChaChaPoly_BLAKE2b\0KairiRoomPSK/v16\0Co-op Tests\0")
    with open(mix, "wb") as f:       # 0.2.5's NO_MELTY DLL: sockets, no room
        f.write(b"MZ...WS2_32.dll\0\0sendto\0\0recvfrom\0")
    with open(so, "wb") as f:
        f.write(b"\x7fELF....\0sendto\0recvfrom\0Noise_IXpsk2\0KairiRoom\0Co-op Tests\0")
    assert udpnet_markers.kind(sp) == "none" and udpnet_markers.kind(mp) == "udp" and udpnet_markers.kind(so) == "udp"
    assert udpnet_markers.kind(mix).startswith("mixed")
    assert udpnet_markers.main(["--want", "none", sp]) == 0 and udpnet_markers.main(["--want", "none", mp]) == 1
    assert udpnet_markers.main(["--want", "udp", mp, so]) == 0
    # mkzip: github single player needs "none", --multiplayer needs "udp", the zip name must be the updater's; melty: not checked
    v = "0.3.0-alpha"
    assert mkzip.kind_mismatch("github", False, sp, v, "x/" + pkgkind.win_asset(v, False)) == []
    assert mkzip.kind_mismatch("github", True, mp, v, "x/" + pkgkind.win_asset(v, True)) == []
    assert "a multiplayer DLL" in mkzip.kind_mismatch("github", False, mp, v)[0]
    assert "a DLL without UDP net" in mkzip.kind_mismatch("github", True, sp, v)[0]
    assert "mixed" in mkzip.kind_mismatch("github", False, mix, v)[0]
    assert "Update.bat looks for that name" in mkzip.kind_mismatch("github", True, mp, v, pkgkind.win_asset(v, False))[0]
    assert mkzip.kind_mismatch("melty", False, mp, v, "whatever.zip") == []
    print("OK   DLL kind markers + mkzip.kind_mismatch")


def fake_release(d, name, multi):
    rel = os.path.join(d, name)
    os.makedirs(os.path.join(rel, "bin"))
    for n in gameside.NEEDED:
        with open(os.path.join(rel, "bin", n), "wb") as f:
            f.write(b"x")
    m = {"release": "Legend of Kairi", "version": "0.3.0-alpha"}
    if multi:
        m["multiplayer"] = True
    with open(os.path.join(rel, "manifest.json"), "w") as f:
        json.dump(m, f)
    return rel


def test_game_side(d):
    sw = os.path.join(d, "sw")
    os.makedirs(sw)
    old = gameside.POWERSHELL
    gameside.POWERSHELL = os.path.join(d, "no", "powershell.exe")     # no real shortcuts: each one logs a line
    try:
        # the single-player download in a fresh folder: Solo + bug report only, one shortcut tried
        rel = fake_release(d, "sp & co", False)
        logs = []
        r = gameside.install_game_side(rel, sw, logs.append, release=rel)
        assert set(r) == {"solo", "bugreport", "bin", "shortcuts", "removed", "amd_removed"}, r      # = 0.2.5's result
        assert os.path.isfile(r["solo"]) and not os.path.exists(os.path.join(rel, gameside.MULTI)) and r["removed"] == []
        tried = [l for l in logs if "could not make the shortcut" in l]
        assert len(tried) == 1 and gameside.SHORTCUTS[0][0] in tried[0], logs
        assert any(l == "[game] launchers: %s, %s (+ %s)" % (gameside.SOLO, gameside.BUGREPORT, gameside.BUGREPORT_PS1) for l in logs), logs
        solo = open(r["solo"], encoding="utf-8").read()
        assert "SAVAGEWIND_SORA_SOLO=1" in solo and "ROOMKEY" not in solo and "SORA_NET=1" not in solo
        # the multiplayer download over the same folder (switching): its launcher with the friends + key of the box
        mrel = fake_release(d, "mp", True)
        shutil.copytree(os.path.join(mrel, "bin"), os.path.join(rel, "bin"), dirs_exist_ok=True)
        shutil.copy2(os.path.join(mrel, "manifest.json"), os.path.join(rel, "manifest.json"))     # what an update copies
        logs = []
        r = gameside.install_game_side(rel, sw, logs.append, release=rel, friends={"peers": "tyler-pc:7790", "key": "switch key 12", "name": "Tyler", "port": 7794})
        mb = os.path.join(rel, gameside.MULTI)
        assert r["multi"] == mb and gameside._kept_peers(mb) == "tyler-pc:7790" and gameside._kept_key(mb) == "switch key 12" and gameside._kept_name(mb) == "Tyler" and gameside._kept_port(mb) == 7794, logs
        assert len([l for l in logs if "could not make the shortcut" in l]) == len(gameside.SHORTCUTS) == 2, logs
        # back to the single-player download: the Multiplayer launcher + its shortcut go, kept as text in work/removed
        with open(os.path.join(rel, gameside.OLD_MULTI_LNK), "wb") as f:
            f.write(b"lnk")
        with open(os.path.join(rel, "manifest.json"), "w") as f:
            json.dump({"release": "Legend of Kairi", "version": "0.3.0-alpha"}, f)
        logs = []
        r = gameside.install_game_side(rel, sw, logs.append, release=rel)
        assert r["removed"] == [gameside.MULTI, gameside.OLD_MULTI_LNK] and not os.path.exists(mb), (r, logs)
        assert not os.path.exists(os.path.join(rel, gameside.OLD_MULTI_LNK))
        kept = os.path.join(rel, *gameside.REMOVED_DIR, gameside.MULTI + ".txt")
        assert gameside._kept_key(kept) == "switch key 12" and "tyler-pc" in open(kept, encoding="utf-8").read()
        assert any("single-player download" in l for l in logs) and not any("switch key" in l or "tyler-pc" in l for l in logs), logs
        # and the multiplayer download once more, no box values (Update.bat): friends, key, name AND port come back from work/removed
        with open(os.path.join(rel, "manifest.json"), "w") as f:
            json.dump({"release": "Legend of Kairi", "version": "0.3.0-alpha", "multiplayer": True}, f)
        r = gameside.install_game_side(rel, sw, print if os.environ.get("V") else (lambda s: None), release=rel)
        assert gameside._kept_peers(mb) == "tyler-pc:7790" and gameside._kept_key(mb) == "switch key 12" and gameside._kept_name(mb) == "Tyler" and gameside._kept_port(mb) == 7794 and r["key_set"]
        # a hand-cleared key in an existing launcher is NOT refilled from the old copy
        gameside.set_multi_values(mb, "100.5.5.5:7790", "")
        gameside.install_game_side(rel, sw, lambda s: None, release=rel)
        assert gameside._kept_key(mb) == "", "the moved-aside key only fills a launcher that is not there"
    finally:
        gameside.POWERSHELL = old
    print("OK   game side: single player = 0.2.5's (Solo, bug report, 1 shortcut), switching both ways keeps friends + room key")


def test_installer_api(d):
    for multi in (False, True):
        root = fake_release(d, "inst %d" % multi, multi)
        st = installer.State(types.SimpleNamespace(root=root, kit=None, kh2img=None, stock_zip=None))
        st.mine_cache = (1e18, {"tailscale": ["100.88.12.34"], "lan": []})
        st.add_log = lambda s: None
        assert st.multiplayer is multi and st.snapshot(0)["multiplayer"] is multi
        v = installer.friends_view(st)
        r = installer.friends_save(st, {"text": "100.1.1.1", "key": "good room key 1"})
        if multi:
            assert "error" not in v and r.get("ok"), (v, r)
        else:
            assert v == {"error": installer.NO_MULTI} and r == {"error": installer.NO_MULTI}, (v, r)
            assert st.friends == {"peers": "", "key": "", "name": "", "port": 7790} and st.friends_gen == 0 and st.friends_summary() == {"n": 0, "key": False}
            assert not os.path.exists(st.settings_file) or "good room key" not in open(st.settings_file).read()
    # the page: the single-player download hides the Play together row, the Invite button and the multiplayer done text
    js = open(os.path.join(HERE, "ui", "app.js"), encoding="utf-8").read()
    html = open(os.path.join(HERE, "ui", "index.html"), encoding="utf-8").read()
    assert '$("sect-mp").hidden = $("r-mp").hidden = !S.multiplayer;' in js and "L.multi && S.multiplayer" in js
    for el in ('id="sect-mp" hidden', 'id="r-mp" data-help="h-mp" hidden', 'id="play-mp" hidden', 'id="play-sp" hidden'):
        assert el in html, el
    print("OK   installer: Invite friends API refused in the single-player download, state says which one, page hides the box")


def test_optin_config(d):
    """(neon s304-6) GitHub Windows installer.py config() + Linux install.sh config snippet honor manifest data.optin."""
    import re
    import subprocess
    for tag, opt, want_nh in (
        ("no_optin", None, False),
        ("nethorse", ["nethorse"], True),
        ("mixed_unknown", ["nethorse", "bogus", "../evil"], True),
        ("only_unknown", ["bogus"], False),
        ("bad_type", "nethorse", False),
    ):
        rel = fake_release(d, "opt_" + tag, True)
        mp = os.path.join(rel, "manifest.json")
        m = json.load(open(mp, encoding="utf-8"))
        if opt is not None:
            m["data"] = {"build_id": "0123456789abcdef", "optin": opt}
        with open(mp, "w", encoding="utf-8") as f:
            json.dump(m, f)
        assert installer.data_optin(rel) == (["nethorse"] if want_nh else []), (tag, installer.data_optin(rel))
        st = installer.State(types.SimpleNamespace(root=rel, kit=None, kh2img=None, stock_zip=None))
        st.sw = {"path": os.path.join(d, "fake_sw"), "ok": True, "msg": "", "info": {"romfs": os.path.join(d, "fake_sw", "extracted", "romfs")}}
        st.kh2 = {"path": os.path.join(d, "fake_kh2"), "ok": True, "msg": "", "info": {"img": os.path.join(d, "fake_kh2", "Image", "dt"), "exe": os.path.join(d, "fake_kh2", "kh2.exe")}}
        cfgp = st.config()
        cfg = json.load(open(cfgp, encoding="utf-8"))
        assert cfg.get("nethorse") is (True if want_nh else None), (tag, cfg)
        assert "bogus" not in cfg and "../evil" not in cfg, (tag, cfg)
        # Also execute install.sh's exact inline python config writer against this manifest (dry run in temp dir)
        ish = open(os.path.join(HERE, "linux", "install.sh"), encoding="utf-8").read()
        mm = re.search(r'python3 -I -B - "\$BUILD/config\.json".*?<<\'EOF\'.*?\n(.*?)\nEOF', ish, re.S)
        assert mm, "install.sh config.json heredoc not found"
        lcfgp = os.path.join(rel, "linux_cfg.json")
        r = subprocess.run([sys.executable, "-c", mm.group(1), lcfgp, "/kit", "/kh2", "kh2.exe", "/romfs", "/bld", mp],
                           capture_output=True, text=True, check=True)
        assert r.returncode == 0
        lcfg = json.load(open(lcfgp, encoding="utf-8"))
        assert lcfg.get("nethorse") is (True if want_nh else None), (tag, lcfg)
        assert "bogus" not in lcfg and "../evil" not in lcfg, (tag, lcfg)
    assert installer.GROUP_PHASE.get("nethorse") == "other"
    # Also dry-run package_linux.sh's manifest builder with and without --optin nethorse (repo files untouched)
    sb_repo = os.path.normpath(os.path.join(HERE, "..", "sorabuild"))
    psh = open(os.path.join(HERE, "linux", "package_linux.sh"), encoding="utf-8").read()
    pm = re.search(r'python3 -I -B - "\$P" "\$V".*?<<\'EOF\'\n(.*?)\nEOF', psh, re.S)
    assert pm, "package_linux.sh manifest heredoc not found"
    base_n = len(json.load(open(os.path.join(sb_repo, "manifest.deck.json"), encoding="utf-8"))["files"])
    for with_optin in (False, True):
        p = os.path.join(d, "pkg_lin_" + ("nh" if with_optin else "base"))
        os.makedirs(os.path.join(p, "bin"))
        os.makedirs(os.path.join(p, "kit"))
        os.makedirs(os.path.join(p, "tools", "sorabuild", "nethorse"))
        with open(os.path.join(p, "bin", "savagewind"), "wb") as f:
            f.write(b"fake")
        with open(os.path.join(p, "kit", "kit.json"), "wb") as f:
            f.write(b"{}")
        for rel in ("targets.txt", "manifest.deck.json", "manifest.thispc.json",
                    "nethorse/targets.txt", "nethorse/manifest_entries.json"):
            shutil.copy2(os.path.join(sb_repo, rel), os.path.join(p, "tools", "sorabuild", rel))
        if with_optin:
            subprocess.run([sys.executable, "-I", "-B", os.path.join(sb_repo, "optin.py"),
                            "stage", "nethorse", "--tools", os.path.join(p, "tools", "sorabuild"),
                            "--manifest", "manifest.deck.json"], check=True, capture_output=True)
            shutil.copy2(os.path.join(p, "tools", "sorabuild", "manifest.deck.json"), os.path.join(p, "data-manifest.json"))
            args = [p, "0.3.0-alpha", "abc1234", "ec4042eb255e81b4", os.path.normpath(os.path.join(HERE, "..", "..")),
                    "exe=abc1234 so=abc1234", "1", "nethorse"]
        else:
            shutil.copy2(os.path.join(p, "tools", "sorabuild", "manifest.deck.json"), os.path.join(p, "data-manifest.json"))
            args = [p, "0.3.0-alpha", "abc1234", "ec4042eb255e81b4", os.path.normpath(os.path.join(HERE, "..", "..")),
                    "exe=abc1234 so=abc1234", "0"]
        subprocess.run([sys.executable, "-I", "-B", "-c", pm.group(1)] + args, check=True, capture_output=True)
        man = json.load(open(os.path.join(p, "manifest.json"), encoding="utf-8"))
        dm = json.load(open(os.path.join(p, "data-manifest.json"), encoding="utf-8"))
        if with_optin:
            assert man["data"]["optin"] == ["nethorse"] and man["multiplayer"] is True
            assert man["data"]["files"] == base_n + 67 and len(dm["files"]) == base_n + 67
        else:
            assert "optin" not in man["data"] and "multiplayer" not in man
            assert man["data"]["files"] == base_n and len(dm["files"]) == base_n
    print("OK   opt-in nethorse: installer.py config() + linux/install.sh + linux/package_linux.sh honor data.optin")


def test_track_optin():
    """(s307 q9) mkzip --track melty stages nethorse by itself; github only what --optin names; --no-optin = none"""
    t = mkzip.track_optin
    assert t("melty", []) == ["nethorse"]
    assert t("melty", ["nethorse"]) == ["nethorse"]          # the s292 package.sh line still works (no double stage)
    assert t("melty", [], no_optin=True) == []
    assert t("github", []) == []                             # the single-player GitHub zip: no optin key, as before
    assert t("github", ["nethorse"]) == ["nethorse"]         # the GitHub multiplayer zip (checklist Step 4.3)
    assert t("github", [], no_optin=True) == []
    try:
        t("melty", ["nethorse"], no_optin=True)
        raise AssertionError("--no-optin with --optin was accepted")
    except SystemExit:
        pass
    assert tuple(mkzip.MELTY_OPTIN) == installer.OPTIN_KEYS  # every Melty default is a key the installers know
    print("OK   mkzip.track_optin: melty = nethorse by default, github explicit, --no-optin")


def main():
    d = tempfile.mkdtemp(prefix="loktest_2p_", dir=os.environ.get("LOK_TEST_TMP"))
    try:
        test_names()
        test_markers(d)
        test_game_side(d)
        test_installer_api(d)
        test_optin_config(d)
        test_track_optin()
    finally:
        shutil.rmtree(d, ignore_errors=True)
    print("test_twopkg: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
