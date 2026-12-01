"""pkgkind (s293 twopkg): the two GitHub downloads of one release (user s292: "a multiplayer installer and a non multiplayer
installer so people who dont want to install the network stuff dont have too").

  single player  Legend-of-Kairi-<v>.zip                    / Legend-of-Kairi-<v>-linux-x86_64.tar.gz
                 sora_mod built with make NO_UDPNET=1: no socket, no Invite friends box, no Multiplayer launcher / kairi-mp.sh
  multiplayer    Legend-of-Kairi-<v>-multiplayer.zip        / Legend-of-Kairi-<v>-linux-x86_64-multiplayer.tar.gz
                 the UDP room (room key, Noise handshake), Invite friends, Play Legend of Kairi Multiplayer.bat / kairi-mp.sh

The kind is manifest.json "multiplayer": true (mkzip --multiplayer, package_linux.sh --mp); no key = single player, as every
release before 0.3.0 was. Each updater stays on its own kind: Update.bat (selfupdate.py) and the Deck's update.sh take only the
asset of the install's own kind. Switching = download the other one and install it over this folder (README).
The single-player names are the old ones on purpose: an installed 0.2.x updater looks for exactly those, so it never takes
the multiplayer download. The Linux multiplayer name ends in -multiplayer AFTER -linux-x86_64: the 0.2.x update.sh only takes
a name that ends in -linux-x86_64.tar.gz. The shell copies of these names (linux/package_linux.sh, linux/update.sh) are
checked against this file by sb/s292/linuxcheck/config_drift.py.
"""
MP_SUFFIX = "-multiplayer"
NAME_STEM = "Legend-of-Kairi-"
TOP = "Legend of Kairi"


def is_multi(manifest):
    """a release / install manifest.json (dict) -> True for the multiplayer download (only a real True counts)"""
    return isinstance(manifest, dict) and manifest.get("multiplayer") is True


def win_asset(version, multi):
    return "%s%s%s.zip" % (NAME_STEM, version, MP_SUFFIX if multi else "")


def linux_asset(version, multi):
    return "%s%s-linux-x86_64%s.tar.gz" % (NAME_STEM, version, MP_SUFFIX if multi else "")


def zip_top(version, multi):
    """the one folder inside the Windows zip (what Windows' Extract All shows); the updater drops it"""
    return "%s %s%s" % (TOP, version, " Multiplayer" if multi else "")


def label(multi):
    return "multiplayer" if multi else "single player"
