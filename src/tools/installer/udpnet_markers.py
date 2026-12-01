"""udpnet_markers (s293 twopkg): is a sora_mod.dll / sora_mod.so the SINGLE-PLAYER one (built with make NO_UDPNET=1) or the
MULTIPLAYER one? Read from the file's bytes only (no objdump, no running it), so the dev PC (mkzip, build_github_dll.sh) and the
Deck (package_linux.sh, the system python3) check it the same way.

  python udpnet_markers.py --want none|udp <sora_mod.dll | sora_mod.so> [...]    exit 0 = every file is what --want says

  none = the single-player package's: no socket call imported (WS2_32.dll / sendto / recvfrom / WSAStartup; on Linux the
         dynamic symbols sendto / recvfrom / socket) and none of the UDP room's own strings (Noise handshake name, KairiRoom
         labels, the Debug Menu's Co-op Tests rows)
  udp  = the multiplayer package's: the UDP room's strings and a socket import are both there
Dev PC only (mkzip SKIP_TOOLS); the Linux package copy runs from the build tree.
"""
import sys

# (s305: IXpsk2 since s293 mpsec5, was NNpsk0) the UDP room's own strings (runtime/sora_noise.h, sora_net_udp.h, sora_dbgcoop_core.h); none of them is in a NO_UDPNET build
ROOM = (b"Noise_IXpsk2", b"KairiRoom", b"Co-op Tests")
# socket imports: a PE import names its DLL + each function (hint/name table, NUL-terminated); an ELF .so names its dynamic
# symbols in .dynstr, NUL-separated
SOCK_PE = (b"ws2_32.dll",)
SOCK_NAMES = (b"sendto", b"recvfrom", b"WSAStartup", b"socket")


def scan(path):
    """-> {"room": [room strings found], "sock": [socket imports found], "elf": bool}"""
    with open(path, "rb") as f:
        b = f.read()
    elf = b[:4] == b"\x7fELF"
    low = b.lower()
    room = [m.decode() for m in ROOM if m in b]
    sock = [m.decode() for m in SOCK_PE if m in low] if not elf else []
    sock += [m.decode() for m in SOCK_NAMES if (b"\0" + m + b"\0") in b]
    return {"room": room, "sock": sock, "elf": elf}


def kind(path):
    """'none' (single player), 'udp' (multiplayer) or 'mixed: ...' (neither: a broken build)"""
    s = scan(path)
    if not s["room"] and not s["sock"]:
        return "none"
    if len(s["room"]) == len(ROOM) and s["sock"]:
        return "udp"
    return "mixed: room strings %s, socket imports %s" % (s["room"] or "none", s["sock"] or "none")


def main(argv):
    if len(argv) < 3 or argv[0] != "--want" or argv[1] not in ("none", "udp"):
        print(__doc__)
        return 2
    want, bad = argv[1], 0
    for p in argv[2:]:
        try:
            k = kind(p)
        except OSError as e:
            print("udpnet_markers: %s: cannot read (%s)" % (p, e))
            bad += 1
            continue
        s = scan(p)
        ok = k == want
        print("udpnet_markers: %s %s: %s (room strings %d, socket imports %s)%s" % (
            "OK" if ok else "WRONG", p, "single player, no UDP net" if k == "none" else "multiplayer, UDP net" if k == "udp" else k,
            len(s["room"]), ",".join(s["sock"]) or "none", "" if ok else "  <- want %s" % want))
        bad += not ok
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
