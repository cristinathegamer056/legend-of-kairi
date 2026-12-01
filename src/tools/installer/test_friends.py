"""(s292 mp1b) host test of the installer's "Invite friends" box on the server side: friends_view / friends_save (no socket, no
game): checked values, kept in choices.json (and read back by a new installer run), written into the installed Multiplayer
launcher's two lines, never while the launchers are written, "later" + the game step's catch-up, the summary for the setup row,
the log never has the addresses or the key, my_addresses without Tailscale / with a fake one.
python tools/installer/test_friends.py"""
import json
import os
import shutil
import subprocess
import sys
import tempfile
import types

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gameside  # noqa: E402
import installer  # noqa: E402


def make_state(root):
    st = installer.State(types.SimpleNamespace(root=root, kit=None, kh2img=None, stock_zip=None))
    st.mine_cache = (1e18, {"tailscale": ["100.88.12.34"], "ts_name": "my-deck.tail1234.ts.net", "lan": ["192.168.1.20"]})
    st.multiplayer = True   # (s293 twopkg) the box is the multiplayer download's (test_twopkg.py: the single-player one refuses)
    return st


def main():
    d = tempfile.mkdtemp(prefix="loktest_fr_", dir=os.environ.get("LOK_TEST_TMP"))
    try:
        root = os.path.join(d, "Legend of Kairi & co")
        sw = os.path.join(d, "sw")
        os.makedirs(root)
        os.makedirs(sw)
        st = make_state(root)
        logs = []
        st.add_log = logs.append
        v = installer.friends_view(st)
        assert v["peers"] == [] and v["key"] == "" and v["name"] == "" and v["launcher"] == "" and v["max"] == 3 and v["port"] == 7790, v
        assert v["mine"]["tailscale"] == ["100.88.12.34"] and v["mine"]["ts_name"] == "my-deck.tail1234.ts.net", v
        assert st.friends_summary() == {"n": 0, "key": False}
        # refused: invalid address/name, own IP, own Tailscale full/short name, bad name, bad port, no key, short key, too long
        for body, field, word in (({"text": "not_valid!", "key": "good key 1234"}, "peers", "not a Tailscale name"),
                                  ({"text": "-badhost", "key": "good key 1234"}, "peers", "not a Tailscale name"),
                                  ({"text": "bad..host", "key": "good key 1234"}, "peers", "not a Tailscale name"),
                                  ({"text": "1.2.3", "key": "good key 1234"}, "peers", "not a Tailscale name"),
                                  ({"text": "100.88.12.34", "key": "good key 1234"}, "peers", "own address"),
                                  ({"text": "my-deck.tail1234.ts.net", "key": "good key 1234"}, "peers", "own address"),
                                  ({"text": "my-deck", "key": "good key 1234"}, "peers", "own address"),
                                  ({"text": "localhost", "key": "good key 1234"}, "peers", "own address"),
                                  ({"text": "LOCALHOST:7795", "key": "good key 1234"}, "peers", "own address"),
                                  ({"text": "localhost.", "key": "good key 1234"}, "peers", "own address"),
                                  ({"text": "100.1.1.1", "key": ""}, "key", "room key is needed"),
                                  ({"text": "100.1.1.1", "key": "short"}, "key", "too short"),
                                  ({"text": "100.1.1.1", "key": "good key 1234", "name": "1234567890123456"}, "name", "1 to 15"),
                                  ({"text": "100.1.1.1", "key": "good key 1234", "name": 'bad"name'}, "name", "1 to 15"),
                                  ({"text": "100.1.1.1", "key": "good key 1234", "port": "80"}, "port", "1024 and 65535"),
                                  ({"text": "100.1.1.1", "key": "good key 1234", "port": "70000"}, "port", "1024 and 65535"),
                                  ({"text": "100.1.1.1", "key": "good key 1234", "port": "abc"}, "port", "1024 and 65535"),
                                  ({"text": "1" * 4001, "key": "good key 1234"}, "peers", "too long")):
            r = installer.friends_save(st, body)
            assert r.get("error") and r["field"] == field and word in r["error"], (body, r)
        # (s304-8 #18) COMPUTERNAME is refused case-insensitively with the own-address message
        old_cn = os.environ.get("COMPUTERNAME")
        os.environ["COMPUTERNAME"] = "MY-WIN-BOX"
        try:
            for self_nm in ("MY-WIN-BOX", "my-win-box", "My-Win-Box:7795"):
                r = installer.friends_save(st, {"text": self_nm, "key": "good key 1234"})
                assert r.get("error") and r["field"] == "peers" and "own address" in r["error"], (self_nm, r)
        finally:
            if old_cn is None:
                del os.environ["COMPUTERNAME"]
            else:
                os.environ["COMPUTERNAME"] = old_cn
        assert st.friends == {"peers": "", "key": "", "name": "", "port": 7790} and st.friends_gen == 0, "nothing kept after a refusal"
        # accepted: MagicDNS short + FQDN + IPv4:port, custom display name, custom port
        r = installer.friends_save(st, {"text": "tyler-pc\nalex.tail1234.ts.net:7792\n100.2.2.2:7791",
                                        "key": "  our room key  ", "name": "  SoraOne  ", "port": "7795"})
        assert r["ok"] and r["peers"] == ["tyler-pc:7790", "alex.tail1234.ts.net:7792", "100.2.2.2:7791"] and r["key"] == "our room key" and r["name"] == "SoraOne" and r["port"] == 7795 and r["later"], r
        assert json.load(open(st.settings_file))["friends"] == {"peers": "tyler-pc:7790,alex.tail1234.ts.net:7792,100.2.2.2:7791", "key": "our room key", "name": "SoraOne", "port": 7795}
        assert st.friends_summary() == {"n": 3, "key": True}
        vv = installer.friends_view(st)
        assert vv["peers"] == ["tyler-pc:7790", "alex.tail1234.ts.net:7792", "100.2.2.2:7791"] and vv["name"] == "SoraOne" and vv["port"] == 7795
        assert not any("tyler-pc" in l or "our room key" in l or "SoraOne" in l for l in logs) and any("3 address(es), room key set, port 7795" in l for l in logs), logs
        # a new installer run reads choices.json back
        st2 = make_state(root)
        assert st2.friends == {"peers": "tyler-pc:7790,alex.tail1234.ts.net:7792,100.2.2.2:7791", "key": "our room key", "name": "SoraOne", "port": 7795} and not st2.friends_now
        # an installed launcher: Save writes PEERS, ROOMKEY, PLAYERNAME, NETPORT (empty when 7790)
        bat = os.path.join(st.root, gameside.MULTI)     # (st.root: forward slashes, as the installer keeps it)
        gameside._write_bat(bat, gameside.launcher_text(True, sw, "100.9.9.9:7790", "hand key 99", "0.3.0-alpha", name="HandName", port=7799))
        v2 = installer.friends_view(st2)
        assert v2["key"] == "hand key 99" and v2["name"] == "HandName" and v2["port"] == 7799, "the launcher (a hand edit) wins over choices.json"
        # (s304-8 #17) hand-cleared PLAYERNAME / NETPORT in an existing .bat stay cleared (choices.json does NOT resurrect them)
        gameside._write_bat(bat, gameside.launcher_text(True, sw, "100.9.9.9:7790", "hand key 99", "0.3.0-alpha", name="", port=7790))
        v2c = installer.friends_view(st2)
        assert v2c["name"] == "" and v2c["port"] == 7790, (v2c, "existing .bat wins over choices.json on not-now path")
        ms_nobat = gameside.multi_settings(os.path.join(d, "no_bat_yet"), dict(st2.friends, now=False))
        assert ms_nobat["name"] == "SoraOne" and ms_nobat["port"] == 7795, (ms_nobat, "choices.json fills when there is no .bat")
        gameside._write_bat(bat, gameside.launcher_text(True, sw, "100.9.9.9:7790", "hand key 99", "0.3.0-alpha", name="HandName", port=7799))
        r = installer.friends_save(st2, {"text": "tyler-pc", "key": "third key 33", "name": "Tyler", "port": "7790"})
        assert r["written"] == bat and not r["later"] and r["port"] == 7790, r
        assert gameside._kept_peers(bat) == "tyler-pc:7790" and gameside._kept_key(bat) == "third key 33"
        assert gameside._kept_name(bat) == "Tyler" and gameside._kept_port(bat) == 7790
        assert 'set "NETPORT="' in open(bat, encoding="utf-8").read(), "default port 7790 leaves NETPORT empty"
        r = installer.friends_save(st2, {"text": "100.3.3.3", "key": "third key 33", "name": "Tyler", "port": "7798"})
        assert gameside._kept_port(bat) == 7798 and 'set "NETPORT=7798"' in open(bat, encoding="utf-8").read()
        assert installer.friends_view(st2)["peers"] == ["100.3.3.3:7790"]
        # while the launchers are written: not written now, the game step catches up (fgen check in _run2)
        st2.status, st2.phase_state["game"] = "running", "run"
        r = installer.friends_save(st2, {"text": "100.4.4.4", "key": "fourth key 4"})
        assert r["later"] and gameside._kept_peers(bat) == "100.3.3.3:7790", r
        st2.phase_state["game"] = "done"     # past the game step: written at once
        r = installer.friends_save(st2, {"text": "100.5.5.5", "key": "fifth key 55"})
        assert r["written"] == bat and gameside._kept_key(bat) == "fifth key 55", r
        # cleared (both empty)
        st2.status = "done"
        r = installer.friends_save(st2, {"text": "", "key": "", "name": "", "port": ""})
        assert r["ok"] and r["peers"] == [] and r["key"] == "" and r["name"] == "" and r["port"] == 7790
        assert gameside._kept_peers(bat) == gameside.PLACEHOLDER and gameside._kept_key(bat) == "" and gameside._kept_name(bat) == "" and gameside._kept_port(bat) == 7790
        assert st2.friends_summary() == {"n": 0, "key": False}
        # a key alone (no addresses yet) is kept
        r = installer.friends_save(st2, {"text": "", "key": "key first 11"})
        assert r["ok"] and gameside._kept_key(bat) == "key first 11" and st2.friends_summary() == {"n": 0, "key": True}, r
        # the game step with the box saved in this run: the box wins over the launcher (re-install)
        rel = os.path.join(d, "rel")
        os.makedirs(os.path.join(rel, "bin"))
        for n in gameside.NEEDED:
            open(os.path.join(rel, "bin", n), "wb").close()
        with open(os.path.join(rel, "manifest.json"), "w") as f:
            f.write('{"version": "0.3.0-alpha", "multiplayer": true}')   # (s293 twopkg: the multiplayer download)
        gameside._write_bat(bat, gameside.launcher_text(True, sw, "100.7.7.7:7790", "other key 7"))
        r = gameside.install_game_side(rel, sw, logs.append, release=rel, friends=dict(st2.friends, now=st2.friends_now))
        assert gameside._kept_peers(r["multi"]) == gameside.PLACEHOLDER and gameside._kept_key(r["multi"]) == "key first 11"
        # make a key
        # (s293 mpsec5 "Require 12+ typed") under 12 characters: refused (the game refuses them too); 12+ and made keys: fine
        for n in (1, 7, 8, 11):
            assert gameside.check_key("a" * n)[1] and gameside.key_warning("a" * n) == ""
        assert gameside.check_key("a" * 12) == ("a" * 12, "") and gameside.key_warning("a" * 12) == "" and gameside.key_warning("") == ""
        assert gameside.KEY_MIN == 12 and "at least 12" in gameside.check_key("a" * 11)[1]
        assert gameside.check_key(gameside.make_room_key())[1] == "" and gameside.key_warning(gameside.make_room_key()) == ""
        r = installer.friends_save(st2, {"text": "100.5.5.5", "key": "short key 1"})   # 11
        assert not r.get("ok") and r["field"] == "key" and "at least 12" in r["error"], r
        r = installer.friends_save(st2, {"text": "100.5.5.5", "key": "long enough key"})
        assert r["ok"] and r["warn"] == "", r
        r = installer.friends_save(st2, {"text": "100.5.5.5", "key": "seven77"})
        assert r.get("error") and r["field"] == "key"
        k = gameside.make_room_key()
        assert gameside.check_key(k) == (k, "")
        # my_addresses: fake tailscale.exe (read-only ip -4 + status --json) + fake host addresses; no tailscale.exe = LAN only
        pf = os.path.join(d, "pf")
        os.makedirs(os.path.join(pf, "Tailscale"))
        open(os.path.join(pf, "Tailscale", "tailscale.exe"), "wb").close()
        seen = []

        def run(cmd, **kw):
            seen.append(cmd)
            if cmd[1:] == ["ip", "-4"]:
                return types.SimpleNamespace(stdout=b"100.101.102.103\r\n", returncode=0)
            if cmd[1:] == ["status", "--json"]:
                return types.SimpleNamespace(stdout=b'{"Self":{"HostName":"tyler-pc","DNSName":"tyler-pc.tail9999.ts.net."}}', returncode=0)
            raise AssertionError("unexpected tailscale subcommand: %r" % (cmd,))
        old = os.environ.get("ProgramFiles")
        os.environ["ProgramFiles"] = pf
        try:
            m = gameside.my_addresses(run=run, hostaddrs=["192.168.1.20", "10.0.0.5", "172.20.1.1", "8.8.8.8", "127.0.0.1", "100.101.102.103"])
        finally:
            if old is None:
                del os.environ["ProgramFiles"]
            else:
                os.environ["ProgramFiles"] = old
        assert m == {"tailscale": ["100.101.102.103"], "ts_name": "tyler-pc.tail9999.ts.net", "lan": ["192.168.1.20", "10.0.0.5", "172.20.1.1"]}, m
        assert [c[1:] for c in seen] == [["ip", "-4"], ["status", "--json"]], seen

        def boom(cmd, **kw):
            raise subprocess.TimeoutExpired(cmd, 4)
        os.environ["ProgramFiles"] = pf
        try:
            m = gameside.my_addresses(run=boom, hostaddrs=["192.168.50.2"])
        finally:
            if old is None:
                del os.environ["ProgramFiles"]
            else:
                os.environ["ProgramFiles"] = old
        assert m == {"tailscale": [], "ts_name": "", "lan": ["192.168.50.2"]}, m
        print("OK   Invite friends server side: view / save / MagicDNS / name / port / refuse / keep / write / later / clear / my addresses + ts_name")
        review_fixes(d, sw, pf)
        test_ui_and_deck_shell(d)
        return 0
    finally:
        shutil.rmtree(d, ignore_errors=True)


def review_fixes(d, sw, pf):
    """(s292 review of mp1b) L1 / L2 / L4 / L5 on the server side, and L1's page guard (a text check of ui/app.js)"""
    import socket
    import stat
    # L1: an odd PC name (getaddrinfo raising UnicodeError) and a Tailscale run raising something odd: the box still opens
    real_gai = socket.getaddrinfo

    def gai_boom(*a, **k):
        raise UnicodeError("label empty or too long")
    old = os.environ.get("ProgramFiles")
    socket.getaddrinfo = gai_boom
    os.environ["ProgramFiles"] = pf
    try:
        def odd(cmd, **kw):
            raise ValueError("odd")
        m = gameside.my_addresses(run=odd)
    finally:
        socket.getaddrinfo = real_gai
        if old is None:
            del os.environ["ProgramFiles"]
        else:
            os.environ["ProgramFiles"] = old
    assert m == {"tailscale": [], "ts_name": "", "lan": []}, m
    js = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "ui", "app.js"), encoding="utf-8").read()
    of = js[js.index("async function openFriends"):js.index('$("f-key").addEventListener')]
    assert of.index('FR = null; $("b-fsave").disabled = true;') < of.index('await api("/api/friends")') < of.index(
        'FR = f; $("b-fsave").disabled = false;'), "Save off until the box loaded"
    sv = js[js.index('$("b-fsave").onclick'):]
    assert sv.index("if (!FR) return;") < sv.index('api("/api/friends", {'), "Save does nothing without a loaded box"
    assert "r.note ? r.note" in sv, "the page shows the not-written note"

    # L2: choices.json values are checked again on load (a copied folder / a hand edit never puts odd text in the .bat)
    root = os.path.join(d, "L2 root")
    os.makedirs(os.path.join(root, ".installer-ui"))
    cj = os.path.join(root, ".installer-ui", "choices.json")
    for fr, want in (({"peers": '1.2.3.4:7790"\r\ncalc.exe & rem ', "key": 'k"\r\nstart calc.exe\r\nrem x', "name": 'a"&b', "port": 80},
                      {"peers": "", "key": "", "name": "", "port": 7790}),
                     ({"peers": "100.1.1.1, tyler-pc:7791", "key": " good key 123 ", "name": " Tyler ", "port": 7792},
                      {"peers": "100.1.1.1:7790,tyler-pc:7791", "key": "good key 123", "name": "Tyler", "port": 7792}),
                     ({"peers": ["100.1.1.1"], "key": 12345678, "name": 99, "port": True},
                      {"peers": "", "key": "", "name": "", "port": 7790}),
                     ({"peers": "100.1.1.1", "key": "short", "name": "x" * 20, "port": 99999},
                      {"peers": "100.1.1.1:7790", "key": "", "name": "", "port": 7790}),
                     ({"peers": "127.0.0.1", "key": "x" * 500},
                      {"peers": "", "key": "", "name": "", "port": 7790})):
        with open(cj, "w", encoding="utf-8") as f:
            json.dump({"sw": "", "kh2": "", "friends": fr}, f)
        st = make_state(root)
        assert st.friends == want, (fr, st.friends)

    # L4: a launcher that cannot be written: the Save says so plainly (ok, kept in choices.json, not "later"), no .tmp
    st = make_state(root)
    logs = []
    st.add_log = logs.append
    bat = os.path.join(st.root, gameside.MULTI)
    gameside._write_bat(bat, gameside.launcher_text(True, sw, "100.9.9.9:7790", "hand key 99", "0.3.0-alpha"))
    before = open(bat, "rb").read()
    os.chmod(bat, stat.S_IREAD)
    try:
        r = installer.friends_save(st, {"text": "100.3.3.3", "key": "third key 33"})
        assert r["ok"] and not r["written"] and not r["later"] and r["note"] == gameside.FRIENDS_NOT_WRITTEN, r
        assert open(bat, "rb").read() == before and not os.path.exists(bat + ".tmp")
        assert json.load(open(st.settings_file))["friends"] == {"peers": "100.3.3.3:7790", "key": "third key 33", "name": "", "port": 7790}
        assert any("NOT written into" in l for l in logs) and not any("third key" in l or "100.3.3.3" in l for l in logs), logs
    finally:
        os.chmod(bat, stat.S_IREAD | stat.S_IWRITE)
    r = installer.friends_save(st, {"text": "100.3.3.3", "key": "third key 33"})
    assert r["written"] == bat and r["note"] == "" and gameside._kept_key(bat) == "third key 33", r
    # an older release's launcher (0.1.4: no ROOMKEY line) is not "could not be changed": it is "later" (the next install writes it)
    mb = open(bat, "rb").read()
    with open(bat, "wb") as f:
        f.write(b'@echo off\r\nset "PEERS=100.64.7.7:7790"\r\n')
    r = installer.friends_save(st, {"text": "100.3.3.3", "key": "third key 33"})
    assert r["ok"] and r["later"] and r["note"] == "" and not r["written"], r
    assert gameside.multi_lines_there(bat) is False and gameside.multi_lines_there(bat + ".none") is False
    # (s304-8 #16 + s304-9 #22) an older launcher WITH PEERS + ROOMKEY but WITHOUT PLAYERNAME / NETPORT: writes PEERS+ROOMKEY,
    # tells caller name/port go in later, AND closing + reopening the installer + installing later still keeps name & port!
    with open(bat, "wb") as f:
        f.write(b'@echo off\r\nset "PEERS=100.64.7.7:7790"\r\nset "ROOMKEY=old key 12345"\r\n')
    # (s304-9 #23) older launcher with NO custom name and default port 7790 -> no "later" note
    ok23, note23 = gameside.set_multi_values(bat, "100.4.4.4:7790", "new key 12345", name="", port=7790, detail=True)
    assert ok23 is True and note23 == "", (ok23, note23)
    r23 = installer.friends_save(st, {"text": "100.3.3.3", "key": "third key 33", "name": "", "port": "7790"})
    assert r23["ok"] and r23["written"] == bat and r23["note"] == "", r23
    ok16, note16 = gameside.set_multi_values(bat, "100.4.4.4:7790", "new key 12345", name="Tyler", port=7795, detail=True)
    assert ok16 is True and note16 == "Saved. Your name and port go in at the next install or update.", (ok16, note16)
    r = installer.friends_save(st, {"text": "100.3.3.3", "key": "third key 33", "name": "Tyler", "port": "7795"})
    assert r["ok"] and r["written"] == bat and r["note"] == "Saved. Your name and port go in at the next install or update.", r
    assert gameside._kept_peers(bat) == "100.3.3.3:7790" and gameside._kept_key(bat) == "third key 33"
    assert json.load(open(st.settings_file))["friends"] == {"peers": "100.3.3.3:7790", "key": "third key 33", "name": "Tyler", "port": 7795}
    st_reopen = make_state(root)
    assert not st_reopen.friends_now
    v_reopen = installer.friends_view(st_reopen)
    assert v_reopen["name"] == "Tyler" and v_reopen["port"] == 7795, (v_reopen, "#22: missing lines on older .bat fall back to choices.json")
    ms_upd = gameside.multi_settings(root, dict(st_reopen.friends, now=False))
    assert ms_upd["name"] == "Tyler" and ms_upd["port"] == 7795, (ms_upd, "#22: next install/update picks up saved name and port")
    with open(bat, "wb") as f:
        f.write(mb)
    assert gameside.multi_lines_there(bat)

    # L5: a Save while a run writes the launchers, and that run then FAILS / is STOPPED: the values still go into the launcher
    # (the real _run: its finally calls flush_friends), so the next installer start (where the .bat wins) keeps them
    for end in ("failed", "cancelled"):
        st = make_state(root)
        logs = []
        st.add_log = logs.append
        st.status, st.phase_state["game"] = "running", "wait"
        k = "pending key " + end
        r = installer.friends_save(st, {"text": "100.4.4.4", "key": k})
        assert r["later"] and st.friends_pending and gameside._kept_key(bat) != k, r

        def run2(gen, st=st, end=end):
            st.status = end
            if end == "failed":
                raise RuntimeError("the build stopped")   # (as _run2 would after its own except: here it reaches _run's finally)
        st._run2 = run2
        try:
            st._run(st.gen)
        except RuntimeError:
            pass
        assert gameside._kept_key(bat) == k and gameside._kept_peers(bat) == "100.4.4.4:7790" and not st.friends_pending, end
        assert any("Invite friends: written into" in l for l in logs) and not any(k in l for l in logs), logs
        st2 = make_state(root)      # the next installer start: the launcher has them
        assert installer.friends_view(st2)["key"] == k
    # nothing pending: flush writes nothing (a hand edit of the launcher made meanwhile stays)
    gameside.set_multi_values(bat, "100.6.6.6:7790", "hand edit 66")
    st.flush_friends()
    assert gameside._kept_key(bat) == "hand edit 66"
    # pending but no launcher yet (a first install that failed): nothing written, choices.json has the values
    os.remove(bat)
    st.friends_pending, st.status = True, "failed"
    st.flush_friends()
    assert not os.path.exists(bat) and not st.friends_pending
    print("OK   review fixes: odd PC name / Tailscale error (L1), Save off until loaded (L1 page), choices.json checked on load (L2), "
          "read-only launcher said plainly (L4), Save during a failed / stopped run kept (L5)")


def test_ui_and_deck_shell(d):
    """(neon s304-7) verify Option 1 UI controls (separate Copy room key vs address-only Copy invite, collapsed port, Your name)
    and dry-test Steam Deck kairi-mp.sh helpers (peer_ok, name_ok, port_ok, is_self_peer, cfg_write chmod 600)."""
    here = os.path.dirname(os.path.abspath(__file__))
    html = open(os.path.join(here, "ui", "index.html"), encoding="utf-8").read()
    js = open(os.path.join(here, "ui", "app.js"), encoding="utf-8").read()
    for token in ('id="f-name"', 'id="f-peers"', 'id="f-key"', 'id="b-mkkey"', 'id="b-copykey"',
                  'id="b-fcopy"', 'details class="fadv" id="f-adv"', 'id="f-port"'):
        assert token in html, token
    # User decision #4 + s304-8 #15: Copy invite for friends must NEVER include the room key; Copy room key is separate;
    # non-7790 port shows paste-ready "name:port (100.x.y.z:port)" in Copy invite and Send your friends box (7790 stays as today).
    fc = js[js.index('$("b-fcopy").onclick'):js.index('$("b-fback").onclick')]
    assert "f-key" not in fc and "Room key" not in fc and "inviteCopyText" in fc, fc
    fl = js[js.index("function friendLine"):js.index("async function openFriends")]
    assert "tsName + suf" in fl and "ip + suf" in fl, fl
    ck = js[js.index('$("b-copykey").onclick'):js.index('$("b-fsave").onclick')]
    assert '$("f-key")' in ck and "clipboard.writeText(key)" in ck, ck
    node = shutil.which("node")
    if node:
        js_helpers = js[js.index("function inviteAddrText"):js.index("function friendLine")]
        js_test = js_helpers + r'''
const assert = require("assert");
const f = { version: "0.3.0-alpha", mine: { ts_name: "tyler-pc.tail9999.ts.net", tailscale: ["100.88.12.34"], lan: ["192.168.1.5"] } };
assert.strictEqual(inviteCopyText(f, 7790), "Legend of Kairi 0.3.0-alpha (Multiplayer)\nMy Tailscale: tyler-pc.tail9999.ts.net (100.88.12.34)\nPort: 7790 (UDP)");
assert.strictEqual(inviteCopyText(f, 7795), "Legend of Kairi 0.3.0-alpha (Multiplayer)\nMy Tailscale: tyler-pc.tail9999.ts.net:7795 (100.88.12.34:7795)\nPort: 7795 (UDP)");
assert.strictEqual(inviteAddrText({ ts_name: "", tailscale: ["100.88.12.34"], lan: [] }, 7790), "100.88.12.34");
assert.strictEqual(inviteAddrText({ ts_name: "", tailscale: ["100.88.12.34"], lan: [] }, 7795), "100.88.12.34:7795");
assert.strictEqual(inviteAddrText({ ts_name: "tyler-pc", tailscale: [], lan: [] }, 7795), "tyler-pc:7795");
assert.strictEqual(inviteAddrText({ ts_name: "", tailscale: [], lan: ["192.168.1.5"] }, 7790), "192.168.1.5 (home network only)");
assert.strictEqual(inviteAddrText({ ts_name: "", tailscale: [], lan: ["192.168.1.5"] }, 7795), "192.168.1.5:7795 (home network only)");
assert(!inviteCopyText(f, 7795).includes("Room key"));
'''
        rjs = subprocess.run([node, "-e", js_test], capture_output=True, text=True)
        assert rjs.returncode == 0, (rjs.returncode, rjs.stdout, rjs.stderr)
    # Dry-test Deck kairi-mp.sh helpers when bash/sh is available (never touches any real Deck or game folder)
    bash = shutil.which("bash") or (r"C:\msys64\usr\bin\bash.exe" if os.path.isfile(r"C:\msys64\usr\bin\bash.exe") else "")
    kmp = os.path.join(here, "linux", "kairi-mp.sh")
    if bash:
        subprocess.run([bash, "-n", kmp], check=True)
        src = open(kmp, encoding="utf-8").read()
        import re as _re
        assert not _re.search(r"\{[0-9]+,[0-9]*\}", src), "s304-8 #19: kairi-mp.sh must not use awk {n,m} intervals (mawk-safe)"
        helpers = src[src.index("cfg_get()"):src.index('if [ "$1" = "--setup" ]; then')]
        cfgp = os.path.join(d, "multiplayer.txt").replace("\\", "/")
        test_sh = (
            'set -e\n'
            'PATH="/usr/bin:$PATH"\n'
            f'CFG="{cfgp}"\n'
            + helpers + '\n'
            'run_checks() {\n'
            '  [ "$(peer_ok tyler-pc)" = "tyler-pc:7790" ]\n'
            '  [ "$(peer_ok tyler-pc.tail1234.ts.net:7791)" = "tyler-pc.tail1234.ts.net:7791" ]\n'
            '  [ "$(peer_ok 100.64.1.2)" = "100.64.1.2:7790" ]\n'
            '  [ "$(peer_ok 100.64.1.2:7795)" = "100.64.1.2:7795" ]\n'
            '  ! peer_ok 127.0.0.1\n'
            '  ! peer_ok 1.2.3\n'
            '  ! peer_ok 999.1.2.3\n'
            '  ! peer_ok -badhost\n'
            '  ! peer_ok "bad..host"\n'
            '  ! peer_ok "bad_host!"\n'
            '  ! peer_ok "tyler-pc:0"\n'
            '  ! peer_ok "tyler-pc:70000"\n'
            '  ! peer_ok "tyler-pc:123456"\n'
            '  name_ok "Sora" && name_ok "Tyler 123" && ! name_ok "1234567890123456" && ! name_ok "bad&name"\n'
            '  [ "$(port_ok "")" = "7790" ] && [ "$(port_ok 7791)" = "7791" ] && ! port_ok 80 && ! port_ok 70000 && ! port_ok 123456\n'
            '}\n'
            'run_checks\n'
            '# (s304-8 #19) Also verify with gawk --traditional (disables {n,m} intervals like older mawk)\n'
            'if command -v gawk >/dev/null 2>&1; then\n'
            '  awk() { command gawk --traditional "$@"; }\n'
            '  run_checks\n'
            '  unset -f awk\n'
            'fi\n'
            'is_self_peer "tyler-pc" "100.1.2.3" "tyler-pc.tail1.ts.net" "mydeck"\n'
            'is_self_peer "100.1.2.3" "100.1.2.3" "tyler-pc.tail1.ts.net" "mydeck"\n'
            'is_self_peer "localhost" "100.1.2.3" "tyler-pc.tail1.ts.net" "mydeck"\n'
            'is_self_peer "LOCALHOST." "100.1.2.3" "tyler-pc.tail1.ts.net" "mydeck"\n'
            'is_self_peer "mydeck" "100.1.2.3" "" "MYDECK.local"\n'
            'is_self_peer "MYDECK.LOCAL" "100.1.2.3" "" "mydeck.local"\n'
            '! is_self_peer "alex-pc" "100.1.2.3" "tyler-pc.tail1.ts.net" "mydeck"\n'
            '# (s304-9 #24) my_host fallbacks when `hostname` produces nothing (/etc/hostname, /proc/sys/kernel/hostname)\n'
            'hostname() { return 1; }\n'
            f'printf "steamdeck-etc.\\n" > "{cfgp}.etc"\n'
            f'printf "steamdeck-proc\\n" > "{cfgp}.proc"\n'
            f'[ "$(ETC_HOSTNAME="{cfgp}.etc" PROC_HOSTNAME="{cfgp}.proc" my_host)" = "steamdeck-etc" ]\n'
            f'[ "$(ETC_HOSTNAME="{cfgp}.missing" PROC_HOSTNAME="{cfgp}.proc" my_host)" = "steamdeck-proc" ]\n'
            'unset -f hostname\n'
            '[ "$(fmt_mine "steamdeck.tail1.ts.net" "100.1.2.3" "7790")" = "steamdeck.tail1.ts.net (100.1.2.3)" ]\n'
            '[ "$(fmt_mine "steamdeck.tail1.ts.net" "100.1.2.3" "7795")" = "steamdeck.tail1.ts.net:7795 (100.1.2.3:7795)" ]\n'
            '[ "$(fmt_mine "" "100.1.2.3" "7790")" = "100.1.2.3" ]\n'
            '[ "$(fmt_mine "" "100.1.2.3" "7795")" = "100.1.2.3:7795" ]\n'
            '[ "$(fmt_mine "steamdeck" "" "7795")" = "steamdeck:7795" ]\n'
            'cfg_write "tyler-pc:7790" "kairi-abcd-efgh-jkmn" "Sora" "7790"\n'
            '[ "$(cfg_get PEERS)" = "tyler-pc:7790" ]\n'
            '[ "$(cfg_get ROOMKEY)" = "kairi-abcd-efgh-jkmn" ]\n'
            '[ "$(cfg_get PLAYERNAME)" = "Sora" ]\n'
            '[ -z "$(cfg_get NETPORT)" ]\n'
            'cfg_write "tyler-pc:7790" "kairi-abcd-efgh-jkmn" "Tyler" "7795"\n'
            '[ "$(cfg_get PLAYERNAME)" = "Tyler" ]\n'
            '[ "$(cfg_get NETPORT)" = "7795" ]\n'
        )
        sh_path = os.path.join(d, "test_kmp.sh")
        with open(sh_path, "w", encoding="utf-8", newline="\n") as f:
            f.write(test_sh)
        r = subprocess.run([bash, sh_path], capture_output=True, text=True)
        assert r.returncode == 0, (r.returncode, r.stdout, r.stderr)
        assert "chmod 600" in src
    print("OK   UI controls (address-only Copy invite, separate Copy room key, name, collapsed port) + kairi-mp.sh dry tests")


sys.exit(main())
