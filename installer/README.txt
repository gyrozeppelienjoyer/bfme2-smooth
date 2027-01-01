BFME2 SMOOTH
A mod for The Lord of the Rings: The Battle for Middle-earth II, version 1.06

What it does: 120 pictures a second instead of 30, smoother movement, smooth edges, sharper text
and textures, a smaller interface for wide screens, a livelier camera, and playing over Steam.


WHAT YOU NEED
- Your own installed copy of the game in version 1.06, with your own serial number.
  The game refuses two players with the same number.
- For playing together: Steam, running and signed in, and the other players in your friends list.


INSTALL
1. Unpack the whole zip, anywhere.
2. Optional: unpack the second zip with the sharp textures into the same place.
3. Double-click Install.cmd. If Windows warns you, choose "More info" and "Run anyway".
4. Start the game as usual.

Uninstall.cmd takes everything out again.


UPDATES
The mod updates itself. Each time the game starts, it looks for a new version on GitHub, which takes
less than a second, and uses it right away. It only accepts versions signed by the maker of this mod,
and it sends nothing about you. Without internet the game simply starts with the version you have.
To switch it off, write auto=0 in BFME2Smooth.ini. The sharp textures are not part of this.


PLAYING TOGETHER OVER STEAM
1. Everybody starts Steam, then the game.
2. Everybody chooses MULTIPLAYER, then STEAM in the main menu. Wait about 10 seconds: the chat
   there says "Steam: connected with 1 friend".
3. One player creates a game, the others see it in the list and join.

NETWORK in the same menu is the normal network, for a real LAN or a program like Radmin VPN.

Good to know:
- Steam shows you as playing "Spacewar" while you do this. That is a test game from Valve that
  hobby projects use. It is not officially approved for mods.
- Everybody must be a Steam friend of everybody else in the match.
- Don't be "Invisible" or "Offline" in Steam, and friends must be allowed to see your game
  details (Steam profile, privacy settings).
- Every player needs a different name in the game.


SETTINGS
BFME2Smooth.ini in the game's folder. Some examples:
  fps=120          pictures a second
  uisize=70        size of the interface in percent, 100 = original
  smoothedges=8    0 = off
  dyncam=1         0 = the original camera
  steam=1          0 = no STEAM button, the original ONLINE button instead


IF SOMETHING GOES WRONG
- "Steam: not connected": is Steam running and signed in? If the game runs in Windows XP mode or
  as administrator, Steam refuses it. Right-click lotrbfme2.exe, Properties, Compatibility, and
  take out all the ticks. The mod repairs the crash that XP mode was needed for.
- The game doesn't start: try the Windows XP (Service Pack 3) mode on that same page. Everything
  works then, except playing over Steam.
- "Out of sync" or a broken connection in a match: everybody sends the file BFME2Smooth.log from
  the game's folder to the one who made this mod. It contains no names and no passwords.


LICENCE
The mod is free software under the GNU GPL, version 3 (https://www.gnu.org/licenses/gpl-3.0.html),
without any warranty. Its source is in the folder "source". It was written from scratch, but it
owes a lot of knowledge to two other GPL projects:
  SAGE-Unlocked by TheeHorse   https://github.com/TheeHorse/SAGE-Unlocked
  bfme2-mac by salexpro        https://github.com/salexpro/bfme2-mac
The game and its pictures belong to their owners. The sharp textures are made from the game's own
pictures: only for people who have the game.
