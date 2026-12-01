<!-- (s292 mp1b, s293 twopkg) The text for the public README (github tvllerr repo) for 0.3.0 = TWO downloads per release
     (single player / multiplayer, tools/installer/pkgkind.py). Not shipped in a release; the main session pastes it at
     release time. V below = the release (0.3.0-alpha unless the user picks another).
     1. The WARNING box at the top: replace the line "**0.2.5-alpha plays on your own.** Co-op is in 0.1.4-alpha ..." with
        > **Two downloads:** single player (no network code at all) or multiplayer. See [Which download?](#which-download).
     2. "## Which version do I need?" is REPLACED by "## Which download?" below.
     3. "## Install" step 1 is REPLACED by the step 1 below; add the "Switching" line after "**Updating:**".
     4. "## Multiplayer" is REPLACED by the "## Multiplayer (Tailscale)" section below (keep the gif line above it), and
        "## Play" gets the "With friends" line. The safety + as-is text stays ONLY in the multiplayer section. -->

<!-- 2. replaces "## Which version do I need?" -->
## Which download?

Every release has two downloads. Pick one:

| You want to | Windows | Steam Deck / Linux |
|---|---|---|
| Play on your own | `Legend-of-Kairi-V.zip` | `Legend-of-Kairi-V-linux-x86_64.tar.gz` |
| Play with friends too (up to 4 on Windows) | `Legend-of-Kairi-V-multiplayer.zip` | `Legend-of-Kairi-V-linux-x86_64-multiplayer.tar.gz` |

The **single-player** download has no multiplayer code at all: it never opens a network connection, so Windows never asks
about the firewall, and it has no *Invite friends* box or Multiplayer launcher. The **multiplayer** download plays on your
own too, and adds co-op (see [Multiplayer](#multiplayer-tailscale)). Both need Savage Wind **0.6.0-alpha.6** (a 0.5.3-alpha.5
folder is upgraded for you). Everybody in a co-op game needs the very same release.

<!-- 3. replaces "## Install" step 1, and add the Switching line after "**Updating:**" -->
1. Download `Legend-of-Kairi-V.zip` (single player) or `Legend-of-Kairi-V-multiplayer.zip` (multiplayer) from
   [Releases](https://github.com/tvllerr/legend-of-kairi/releases/latest).

**Do not press Update in Savage Wind Configuration.** Legend of Kairi needs Savage Wind 0.6.0-alpha.6; the new 0.7.0 beta does not work with it yet (the game stops with a message if the folder was updated).

**Updating** stays on your download: a single-player install updates to the single-player one, a multiplayer install to the
multiplayer one. **Switching:** download the other one, extract it, start its **Install Legend of Kairi.cmd** and pick
your install folder under **Update an existing install**: your saves stay. Going back to single player removes the Multiplayer launcher and its shortcut (a copy
with your friends' addresses and room key is kept in `work/removed`, and the multiplayer download uses it again).

<!-- 4. ## Play: add under the Solo line (the multiplayer download only) -->
- **With friends:** double-click **Play Legend of Kairi Multiplayer.bat** (or the **Legend of Kairi Multiplayer** shortcut),
  after the set-up below.

## Multiplayer (Tailscale)

> [!NOTE]
> Multiplayer works, but it is still glitchy: enemy positions and copied enemy attacks can be late or out of sync, and a
> hit may not land now and then. Please report what you see.

This is in the **multiplayer** download only (`Legend-of-Kairi-V-multiplayer.zip`, on the Deck
`...-linux-x86_64-multiplayer.tar.gz`). Up to 4 players on Windows (you and 3 friends; a Steam Deck plays with one friend).
Every player:

1. **Installs Tailscale** ([tailscale.com](https://tailscale.com), free) and signs in. Be in **one tailnet**: one of you
   invites the others, or shares his PC with them in Tailscale.
2. **Copies each friend's Tailscale address**: the `100.x.y.z` number Tailscale shows next to each friend's PC.
3. Runs the **exact same Legend of Kairi release** (the game refuses a friend on another release).
4. Starts **Install Legend of Kairi.cmd** again and presses **Invite friends**: puts in the friends' addresses (one a line)
   and a **room key**, the same secret words for everybody (press **Make one** and send it to your friends). Save.
   The box also shows **your own** address to send them. (By hand instead: right-click **Play Legend of Kairi
   Multiplayer.bat** > **Edit**, the `set "PEERS=` and `set "ROOMKEY=` lines.)
5. Double-clicks **Play Legend of Kairi Multiplayer.bat**. The first time, Windows asks to let `savagewind.exe` through
   the firewall: **allow it**. The game uses **UDP port 7790**.

Each player keeps his own save (what the shared play changes is below, under Playing online safely). An update keeps your friends' addresses and
the room key. **Play Legend of Kairi.bat** stays single player.

Steam Deck: see [README-DECK.md](README-DECK.md) > Multiplayer (`kairi-mp.sh --setup`).

### Playing online safely

- **Only play with people you trust.** Anyone with your room key can join your game.
- **Use Tailscale.** It keeps the game's traffic between your own devices and your friends' devices, encrypted.
- **Never port-forward UDP 7790** (or any port) on your router to the internet for this game. You do not need it.
- **The room key is a password.** Do not post it in a chat, a stream, a video or a screenshot, and do not share your
  launcher or `choices.json` with it inside. The bug report (**Make bug report.bat**) takes it out for you. Use the
  **Make one** key, or 16 or more characters; a short or common word is easy to guess.
- If you think someone else has your key, make a new one and send it only to your friends.
- **What a friend's game can change in yours:** only the shared play: loot and drops, map items he picked up (gone in
  your world too, back after a Blood Moon), shared EXP for enemies killed near you, and hits in duels you accepted.
  Your game saves that like your own play. It never runs commands, opens or writes files, or changes your settings, and
  every packet is checked (a broken or hostile one is dropped).
- Legend of Kairi is an **unofficial fan mod**, not made or supported by Nintendo or Square Enix. It is provided **as
  is**, under the MIT License, with **no warranty**: you play online at your own risk.

Synced: players, Drive Forms and effects, skateboards, ragdolls, shared enemy health and deaths, enemies moving and
attacking the same, loot and map objects; menus do not pause the game in a room.
