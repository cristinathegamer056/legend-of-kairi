# Legend of Kairi on the Steam Deck (and other x86_64 Linux)

KH2 Sora in Breath of the Wild on Savage Wind 0.6.0-alpha.6. The game is a native Linux build (no Proton for it).

## Which download?
| You want to | Download |
|---|---|
| Play on your own | `Legend-of-Kairi-<version>-linux-x86_64.tar.gz` (single player: no network code at all) |
| Play with a friend too | `Legend-of-Kairi-<version>-linux-x86_64-multiplayer.tar.gz` (also plays on your own) |

<!-- single player -->
**This is the single-player download.** It has no multiplayer: the game never opens a network connection. To play with a
friend, download the `-multiplayer` package of the same release and install it over this one (`./install.sh` from its
unpacked folder, or `~/LegendOfKairi/update.sh --file` it): your saves and settings stay.
<!-- /single player -->
<!-- multiplayer -->
**This is the multiplayer download:** on your own or with one friend (see Multiplayer below). Do not want the network
part? The single-player package of the same release has none of it; install it over this one the same way.
<!-- /multiplayer -->

## What you need
- Your own BotW 1.9.0 dump (a folder with `exefs/` and `romfs/`), as for Savage Wind itself.
- The Steam KINGDOM HEARTS HD 1.5+2.5 ReMIX installed on the Deck, **unmodded** (a KH2 mod that changed the `kh2_*.pkg`
  files is refused; your KH2 folder is only read, never changed). Only the Steam KH2 is supported.
- A Steam Proton (Proton 11.0 is the one it was checked with; Library > search "Proton 11.0" > Install). Its wine runs one
  Windows tool of the data build. The game itself is native Linux: no Proton for the game.
- About 30 GB free on the Deck (less when the BotW dump is on the same drive: the game files are hard-linked then).
- The Deck PLUGGED IN: the first install builds the mod's data from your KH2 files (about 20-25 minutes).

## Install (Desktop Mode)
1. Download the package (`Legend-of-Kairi-<version>-linux-x86_64.tar.gz`, or the one ending in `-multiplayer.tar.gz`) and unpack it (Dolphin: right-click > Extract > Extract here).
2. Open the unpacked folder, right-click an empty spot > Open Terminal Here (Konsole), and run:

       ./install.sh

   It finds your Steam KH2 and Proton by itself (else it asks, or `--kh2 DIR` / `--proton DIR`), asks for the BotW dump
   folder, downloads the stock Savage Wind 0.6.0-alpha.6 AppImage from the Savage Wind GitHub releases (checked by size +
   sha256), sets the game files up (10-20 minutes the first time), builds the mod's data (20-25 minutes) and checks every
   data file against the list made on a Steam Deck. It installs into `~/LegendOfKairi` (`--dir` to change; `--help`).
   Stopped half-way (sleep, battery)? Run it again: it goes on where it stopped.
3. Add it to Steam: Steam > Games > **Add a Non-Steam Game to My Library...** > Browse... > `~/LegendOfKairi/kairi.sh`
   (set the file type to "All Files") > Add Selected Programs. Do **not** set a compatibility tool (Proton) for it.
   In its Properties you can rename it to "Legend of Kairi".
4. Back to Game Mode > Library > Non-Steam > Legend of Kairi > Play.

The first start waits about a minute once (shaders). A game started outside Steam gets no controller input in Game Mode:
always start it through the Steam shortcut.

<!-- multiplayer -->
## Multiplayer (Tailscale)
The Steam Deck plays with **one** friend (a Windows PC or another Deck — 2 players total). Both of you need the **very same** Legend of Kairi release, Tailscale signed in, and the **same room key**.

### 1. Install Tailscale (free, [tailscale.com](https://tailscale.com))
- **On Windows:** install from [tailscale.com/download](https://tailscale.com/download) and sign in.
- **On the Steam Deck (Desktop Mode -> Konsole):**
  - **Set a password first:** if you have not set a Steam Deck password yet, run `passwd` in Konsole first (`sudo -i` asks for it).
  - Run the exact setup commands from the [deck-tailscale README](https://github.com/tailscale-dev/deck-tailscale) (survives SteamOS updates):
    ```sh
    git clone https://github.com/tailscale-dev/deck-tailscale.git ~/deck-tailscale
    sudo -i
    cd ~deck/deck-tailscale
    bash tailscale.sh
    source /etc/profile.d/tailscale.sh
    tailscale up --qr --operator=deck
    exit
    ```
    Scan the QR code with your phone to sign in.

### 2. Connect your accounts
- **Easiest for everyone — Invite to one tailnet:** one player opens [login.tailscale.com/admin/users](https://login.tailscale.com/admin/users), clicks **Invite external users** (free up to 6 users), and invites the friend. MagicDNS names (`tyler-pc`, `steamdeck`) work automatically on both sides.
- **Alternative for 2 players only (*check in T3*) — Machine Share:** one player opens [login.tailscale.com/admin/machines](https://login.tailscale.com/admin/machines), clicks **`...`** on their PC or Deck, picks **Share...**, and sends the link. **Important on a Share (*check in T3*):** the friend's MagicDNS name does not resolve on the host's tailnet, so **the host types the friend's `100.x.y.z` IP address** (not a name), while the friend can use the shared machine's name or IP.

### 3. Set up your room (`kairi-mp.sh --setup`)
1. In Desktop Mode, open **Konsole** and run:
   ```sh
   ~/LegendOfKairi/kairi-mp.sh --setup
   ```
   *(If you start **Legend of Kairi Multiplayer** before setting it up, it prompts you automatically.)*
2. Fill in the 4 prompts:
   - **Your name:** 1–15 letters or numbers shown over Sora (press Enter for `Sora`).
   - **Friend's Tailscale name or IP:** their Tailscale name (like `tyler-pc` or `tyler-pc.tail1234.ts.net`) or `100.x.y.z` IP (do not type this Deck's own name or address).
   - **Room key:** 12–64 letters, numbers, spaces, `.` `-` `_` (type `m` to make one and send it privately to your friend).
   - **Local UDP port:** press Enter for default `7790` (or pick `1024`–`65535`; if changed, e.g. `7795`, send your friend the paste-ready `name:7795` address printed by `--setup`).
3. Settings are saved to `~/LegendOfKairi/multiplayer.txt` (`chmod 600`, readable only by your Linux user; an update keeps it).
4. Add a second Steam shortcut to `~/LegendOfKairi/kairi-mp.sh` (as in Install step 3, Proton **OFF**; rename it `"Legend of Kairi Multiplayer"`), and play from it. `kairi.sh` stays single player.

The game uses UDP port 7790 by default. SteamOS may run a firewall (`firewalld`); if friends cannot connect, check that UDP 7790 (or your custom port) is allowed on the Deck. Each player keeps their own save.

### Playing online safely
- **Only play with people you trust.** Anyone with your room key can join your game.
- **Use Tailscale.** It keeps the game's traffic between your own devices and your friend's, encrypted.
- **Never port-forward UDP 7790** (or any port) on your router to the internet for this game. You do not need it.
- **The room key is a password.** Do not post it anywhere, and do not share `~/LegendOfKairi/multiplayer.txt` or a
  screenshot of it. Type `m` in the set-up for a good one, or use 16 or more characters; a short or common word is easy
  to guess. Someone else has it? Make a new one and send it only to your friend.
- **What a friend's game can change in yours:** only the shared play: loot and drops, map items he picked up (gone in
  your world too, back after a Blood Moon), shared EXP for enemies killed near you, and hits in duels you accepted.
  Your game saves that like your own play. It never runs commands, opens or writes files, or changes your settings, and
  every packet is checked (a broken or hostile one is dropped).
- Legend of Kairi is an **unofficial fan mod**, not made or supported by Nintendo or Square Enix. It is provided **as
  is**, under the MIT License, with **no warranty**: you play online at your own risk.
<!-- /multiplayer -->

## Saves and settings
`~/LegendOfKairi/sw/save/` and `~/LegendOfKairi/sw/savagewind.ini`. To bring your Windows saves over, copy the
Windows Savage Wind folder's `save/` folder there while the game is closed (back up the Deck's first).

## Update
**Do not press Update in Savage Wind Configuration.** Legend of Kairi needs Savage Wind 0.6.0-alpha.6; the new 0.7.0 beta does not work with it yet (the game stops with a message if the folder was updated).
Desktop Mode, Konsole: `~/LegendOfKairi/update.sh`. It finds the newest Linux release on GitHub, checks the
author's signature, and installs it over yours (saves, settings and the game files are kept). It stays on your kind of
download: a single-player install gets the single-player package, a multiplayer install the `-multiplayer` one. A downloaded
package: `./update.sh --file Legend-of-Kairi-<version>-linux-x86_64.tar.gz` (its `.sig` next to it); a package of the other
kind switches this install to it. A version with new data builds
it on the Deck (20-25 minutes, plugged in); your old version keeps working until the new data is built and checked.

## Logs, problems
- `~/LegendOfKairi/logs/last.log` (start), `~/LegendOfKairi/sw/savagewind.log` (the game), `logs/install.log`.
- "Savage Wind's game code is not the one ..." or "files are from another version": run `install.sh` again.
- "your KINGDOM HEARTS II files are MODDED": remove the KH2 mod (or Steam > Properties > Installed Files > Verify
  integrity), or give an unmodded copy of the KH2 folder with `--kh2 DIR`.
- "came out different again after a rebuild": the data is checked against a Steam Deck build; other Linux PCs are not
  proven yet. Send `~/LegendOfKairi/logs` to the author.
- Uninstall: delete `~/LegendOfKairi` (your saves are in it: copy `sw/save` first) and remove the Steam shortcut.

Licenses: `LICENSES/README.txt`.
