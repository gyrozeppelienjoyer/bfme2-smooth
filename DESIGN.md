# BFME2 Smooth: how our high-FPS mod works

Status (2027-01-01): version 0.15, set to 120 FPS, public on GitHub. Confirmed in the real game: everything up to 0.11, and by the log of 0.13 that the game starts without XP mode and that STEAM connects to the real Steam. Updates were fetched from the real page, but only by a stand-in game so far. Not yet tested: 0.14 or later in the real game, and a match between two PCs. Whether the mod stays in sync in multiplayer is unknown.

Goal: BFME2 1.06 at 60 FPS or more, at normal game speed, without breaking multiplayer.

## How the game keeps time

- The game simulates 5 steps ("ticks") a second. Each tick has 6 phases.
- The stock game runs one phase per drawn frame, then waits 33 ms. So a tick lasts 198 ms, which is 5.05 ticks a second.
- In a network game it makes that wait longer when it gets ahead of the others, and skips it when it falls behind.

## The idea

The engine already has a state for "draw again, but time did not advance". It uses it when a network game waits for data. In that state it redraws the screen but does not move its frame counter, so particles, fades and unit updates stand still.

We draw more often and send the extra frames through that state:

1. A phase may run only when its 33 ms are up. All other frames count as "time did not advance".
2. On every frame, we set how far units are between their old and new position, from a real clock.
3. We feed the animation clock in small steps with the same total as stock. The engine redraws units at their new position only when that clock moves.

Smoke, fire, spells, fades, flashes and selection rings therefore keep their stock speed without any fix of their own. SAGE-Unlocked treats every drawn frame as a full game frame, which is why it needs a fix for each of those.

**Rule for multiplayer:** we never change what is simulated. Tick rate, phase order and the game's own FPS values stay untouched. We use the game's own wait rule for each phase, including the network slowdown and catch-up.

## What gets changed

About 180 bytes in memory, never in a file. Every place is found by its byte pattern. If a core place is missing or looks different, nothing is changed and the game runs as normal.

Addresses are from our `game.dat`. It is a different 1.06 build from the one the other projects describe, so their addresses don't fit.

| Address | What | Why |
|---|---|---|
| `625DD2` | Engine update | Decides whether the next phase may run, sets the blend fraction |
| `62D72E` | Frame limiter | Waits for our frame rate instead of 30 |
| `44C07B` | Animation clock | Small steps, same total |
| `625D38` | "First phase of a tick?" | True on one drawn frame only, as in stock |
| `BC75C4` | Camera scrolling (extra) | Same speed at any frame rate |
| `48CC0F`, `48CC92` | Camera zoom (extra) | Same |
| `48C7E4` | Camera shake (extra) | Same |
| `522C44` | Showing a finished frame (extra) | Draws the FPS counter into the picture first |
| `531FC5` | Making a texture from a picture file (extra) | Hands over the sharper UI picture |
| `83D16A` | Spell menu (extra) | Updated at stock rate. In SAGE-Unlocked it ignored clicks above 30 FPS |

## Sharper UI

The UI pictures were drawn for a screen of about 1024x768, and the game stretches them to 1440p. We replace 802 of them with versions of twice the size, made on this PC from the game's own files. The method is a filter that follows edges, plus light sharpening. No AI, so nothing is redrawn.

The game keeps a picture's original size apart from its texture size, so bigger pictures land in the same place. Pictures are recognised by content (checksum), and no picture file of the game is changed. Below 400 MB of free address space the original pictures are used (see "Memory").

Text is not covered: the game draws it from fonts.

To rebuild the pack: `mod/tools/export_ui.py`, `mod/build/upscale.exe`, `mod/tools/make_pack.py`.

## Sharper world (0.9)

**Units, buildings, trees, effects** (`sharpworld`). 2,943 textures, twice the size, in `BFME2SmoothWorld.pak` (1.4 GB). Same path as the UI: the game hands over a file, we recognise it by its checksum and hand back ours. All original smaller levels of .dds files stay byte for byte; only one sharper level goes on top. Left out: normal maps and data textures, pictures already larger than 512, odd sizes. Below 900 MB of free address space the originals are used (UI: 400 MB).

Trees and bushes share one big picture that the game packs itself: at most 2048 pixels, in cells of 32, with a list of 64 cells. Twice the size would not fit, and then there would be no picture at all. So the cells are 64 pixels and the limit is 4096. If any of these places is not found, the whole world pack stays off.

**Ground** (`sharpground`, `ground.h`). The game bakes the ground in pieces of 16x16 map squares, 32 pixels a square and 32 shades per colour near the camera, 16 pixels further away. We ask for 64 and 32 pixels and DXT1, and fill the texture ourselves: the game's own squares plus a rim of 4 pixels around the piece (so there are no seams), light sharpening, twice the size, compression, all smaller levels. About 1.6 ms a piece on a quiet PC (45 million cycles, spread over up to 8 cores). Same memory as before, because DXT1 is four times smaller than the game's 16-bit format.

**Slanted surfaces** (`sharpslopes`). `SetSamplerState` of the Direct3D device: where smaller copies of a picture are in use, the filter becomes 16x anisotropic. Pictures without smaller copies (UI, shadows, screen effects) are left alone. If Direct3D takes our function out it goes back in; if an overlay sits on top of ours it stays.

To rebuild the pack: `mod/tools/export_world.py`, `mod/build/upscale_world.exe`, `mod/tools/make_pack.py`.

What to look for in the log: `sharp world:` (pictures, MB, left normal, failed, free memory), `sharp ground:` (pieces and ms each; if the worst is above about 8 ms it costs a frame), `slanted surfaces:` (0 or no line = the filter never took effect).

## Mouse stays in the game (0.8)

The game locks the mouse once when it gets the focus, and Windows drops that lock now and then. The mod puts it back on every frame while the game is in front. Alt+Tab frees the mouse. Off with `holdmouse=0`.

## The power menu (fixed in 0.9.1)

Outside multiplayer the power menu pauses the game. Its update function (`83CD3C`) sets the layout, the points and the button pictures. We kept it at the stock rate by skipping it on extra frames, but while paused there are only extra frames, so the menu showed the game's own placeholders ("MISSING: 'APT:...'", black pictures). Now it runs at least every 40 ms. Rule for new hooks: "extra frame" is also true all the time while the game is paused.

## Updates (0.14)

- `dinput8.dll` is only a starter now (`loader.cpp`). It runs while Windows loads the game, where the network can't be used, so it starts `BFME2Smooth\refresh.exe`, waits for it, and then loads `BFME2Smooth\core.dll`, the mod. A new version therefore counts in the same start. The starter itself is not updated; if it has to change, friends need the package again.
- `refresh.exe` reads `version.txt` from the address in the ini (`[update] from`, `auto`). The list has the number, the files, their sizes and SHA-256, and an ECDSA P-256 signature. The public key is built in (`updatekey.h`). The private key is `private\update-key.bin`, readable only by this Windows user on this PC. If it is lost, updates end and everybody needs a new package by hand.
- Refused: wrong or missing signature, damaged files, older numbers, other file names, plain http. Files are fetched and checked first and then swapped by renaming. What happened is in `update.log` and in the mod's log.
- `publish.ps1` (or `Publish.cmd`): next number, build, tests, sign into `latest`, package for new friends, commit and push. `-Local` does everything except the upload. The address comes from the GitHub remote.
- `.gitignore` lets only our own work through: no key, no textures, no game files, no `steam_api.dll`.
- Test: `tests/test_update.py`, with a stand-in page, game and key.

## Play over Steam (0.12)

All LAN traffic (lobby and match) goes through one class of the game. Its five calls to Windows are replaced (`994BA6` bind, `994BE0` getsockname, `994C5A` sendto, `9949D6` recvfrom, `994943` emptying before closing). Players know each other by address and port, so every Steam account gets a made-up address 10.x.x.x, worked out from the account number and the same on every PC. Opening the LAN menu sets the address (`84A9E6`, slot `C3E754`): if it was opened with the STEAM button, we connect to Steam there and put in ours. Sockets opened on that address are carried over Steam, all others are left alone (`steamlan.h`).

- Main menu (0.13): the film's ONLINE button (EA's servers are gone) calls `AptMainMenu::OnlineButtonPressed`. At `91686D` and `916818` the game registers the functions for ONLINE and NETWORK; both now point to ours, which note the choice and open the LAN menu (`915FAB`). The label comes from the text `APT:Online`; `4AABD4` is where a label is filled in, and ours puts in "STEAM".
- Status lines go into the LAN menu's chat through the game's own function for messages (`781C82`, list 1): ready, number of friends, or why it didn't work.
- Steam refuses programs with other rights than its own (Valve's documentation for `SteamAPI_Init`). XP mode makes Windows start the game as administrator, so it must be off for playing over Steam.
- The check for equal serial numbers is the game's copy protection and stays.
- Steam is only contacted when STEAM is chosen. Test app 480 ("Spacewar"), because the game isn't on Steam. We found no statement from Valve that allows or forbids this for mods.
- Who: friends in app 480 whose rich presence has `bfme2smooth` = `1`. Nobody else is written to, and packets from others are dropped. No lobby, so everybody must be a friend of everybody.
- Packets: unreliable, channel 86, 8 bytes in front (mark, version, kind, ports). Calls to everybody go to all friends and back to the caller, as on a network.
- Needs the 32-bit `steam_api.dll` from Valve's Steamworks SDK (`redistributable_bin`). It comes with a `steam_appid.txt` (480). Without the file, or with `steam=0`, the ONLINE button stays as it was. NETWORK is always the real network (also for Radmin VPN).
- Joining compares version number and game data, not the program file.

`start on new Windows`: the game's log of the Windows version leaves the name empty for anything after 2003 and crashes (`A119A6`); it now takes the last name it knows.

Package for friends: `for-friends` (installer, instructions, source, licence), made by `publish.ps1`. Test: `tests/test_steamlan.cpp`.

## Smooth edges (0.11)

The game has no anti-aliasing (multisample type 0, `525177`). FSR was looked into first: only FSR 1 could be built into a DirectX 9 game (2, 3 and 4 need DirectX 12 or Vulkan, motion vectors and depth), and it would make the picture softer for speed we don't need.

Switching it on for the game's own picture would break the effects: they draw into pictures as large as the screen that share the scene's depth buffer, and read the screen in between. So `edges.h` keeps the game's pictures and gives each one as large as the screen a twin with 8 samples per pixel (plus one for the depth). While the world is drawn, the game draws into the twins without knowing. A twin is averaged into the game's picture when the game leaves it, copies from it, or the world is finished. The interface comes afterwards and goes straight into the game's picture, so it is not touched.

- World: begins at `44A74A` (battle) or `44A6AD` (map of the War of the Ring), ends at `44A772`, before the interface. The colour to clear with comes from `44A60F`.
- Questions to Direct3D: every `call [reg+slot]` for SetRenderTarget, GetRenderTarget, SetDepthStencilSurface, GetDepthStencilSurface and StretchRect near a load of the device (`DEDA34`), 16 places, counted; plus `4778E7`, `4A6299`, `4A6309`, `4FABD8`, `51DCDE`.
- Our pictures are given back before the device is reset (`522807`, Alt+Tab) or released (`521843`).
- If anything fails, it switches itself off and says so in the log.
- Not smoothed: leaves, grass and other edges that are only painted into a texture.
- After the world, the game's own depth buffer is empty. Anything 3D drawn together with the interface would not be hidden by the world. Nothing like that is known.

`smoothedges=8` (4, 2, 0 = off). Cost in the test: 0.7 ms a frame with the screen filled 20 times. Test: `tests/test_edges.cpp`.

## Skipping the films at the start (0.11)

`skipintro=1`. The two functions that start the films (`639539` EA, `63BDD7` New Line, Tolkien, intro) ask `PlayIntro` first; that check now always says no (`63955E`, `63BE0A`). The switch itself is not changed, because `63C06A` reads it later and would start the menu in another way.

## Smaller interface (0.10)

The interface is made of "films" (`apt\\*.big`, EA's own Flash) drawn for 1024x768 and stretched over the whole screen, at 2560x1440 by 2.5 across and 1.875 down. So the round panel was a third of the screen high and an oval. `uisize=70` (40 to 100, 100 = original); across it is smaller by 4:3 / screen shape on top of that.

`hud.h` changes the places and sizes in the film **in memory**, after the game has read it and before its film engine gets it (`4ABA14`). The engine uses the same numbers for drawing and for the mouse, and the minimap's window follows what is drawn (`6D317C`), so clicks need nothing extra. Only `Palantir` is changed (36 pieces that lie directly on the screen; spell column, hero bar, help box, side bar and planning mode are loaded into them). Everything belongs to the bottom left corner, except the side bar (right edge) and the planning mode (top).

Three sizes since 0.10.1: panel and the rest `uisize=70`, build menu at the right edge `uisizemenu=95`, icons of heroes and builders `uisizeheroes=90` (40 to 130). The icons keep their distance to the panel, and the help box moves up with them so that it stays above both rows. Numbers on buttons in the build menu are made in the panel's size and enlarged (the film for buttons is shared).

Code of the game that works in pixels had to be told:
- **Texts** of the films are made in their final size (`4AAA23`) and not squeezed when drawn (`4A9579`), so they stay crisp. Ours are recognised by a mark in the letter height (14 -> 14.0014).
- **Scale** asked for by the help box (letters, pictures, height) and the glow around buttons: table `BC581C`, told apart by who asks.
- **Help box, second place**: the script passes it on as a distance and uses it inside the smaller box, so the marker is placed accordingly.
- **Signals on the minimap**: the game gives their place on the screen, converted in `6D4ADF` / `6D4B84`.
- **Buttons around buildings**: 4.69% of the screen's width and 6.25% of its height; both numbers replaced (`9C6DED`, `9C6E16`). Now square.

Left as it is: menus, tooltips at the cursor, the message box at the top, chat, the map of the War of the Ring (`StrategicHUD` switches it off, `Palantir` on again). Tools to read films: `tools/apt2.py` (structure), `tools/act.py` (scripts).

## Right mouse button (0.9.2)

The game scrolls the map while the right button is down and the mouse moves more than 15 pixels (`DragTolerance`, `RightMouseAlwaysScrolls`). At 2560x1440 that happens by accident while ordering. `quickorders=1`: for the first 250 ms of a press it never scrolls (`82EBDF`).

The log now names every jump the game itself makes ("camera: the game jumps N away, asked for at ADDRESS"). Known addresses: 830B7D and 830D09 group number pressed twice within a second, 830EA8 group view key, 9270DD / 927331 hero picture, 69D731 and 82B67C next hero or worker key, 828DE9 and 82B590 fortress, 5DD460 last event, 7BB884 map script.

## Crisper text (0.4)

Letters are already drawn at screen resolution and land on whole pixels. They look soft because the game draws each one 4x too big and averages 4x4 blocks. We keep those averages (`556E2D`), then sharpen the finished letter (`556ED7`, `sharptext.h`): neighbours are subtracted, edges get more contrast, no pixel gets stronger than its strongest neighbour. Size and spacing do not change. Ini: `sharptext`.

## Smoother animations (0.4)

The animation clock and each unit's frame number already had fractions. The routine that poses a model playing one *plain* animation (`563A80`) rounds to whole frames, 30 a second. Right next to it is one that blends (`562BB0`). `OnPoseKind` (`5A483D`) picks the blending one between whole frames. On exact whole frames the original routine stays in use, because the game may read positions for its rules from such poses, and those must match other players' PCs. Ini: `smoothanim`.

745 of the 6163 clips in the game files are plain. The other 5418 are compressed, and their readers already blend. The log of a real match confirmed it: units got a new animation frame on 92 to 96% of the extra frames in a battle (the rest stand still).

## Smoother movement (0.5)

With smooth animations the units still looked choppy, for two reasons. Both come from results the game remembers per *game frame number*, which stands still on our extra frames.

- **Place.** `67628E` works out where a unit is drawn (a curve between the 5-per-second positions, using the blend fraction) and remembers it for that frame number. So bodies moved 30 times a second while the legs animated at 120. On extra frames `OnPlaceKey` (`6762B8`) now compares with a number of our own, one per drawn frame, so the place is worked out once per picture. `OnOffsetKey` (`67144C`) does the same for the short blend after an offset change.
- **Lean and sway.** `67BA95` works out pitch, roll, yaw and height once per game frame and says "nothing" when asked again. So units leaned in one picture and stood upright in the next three: a flicker caused by our extra frames. `OnTilt` (`67BC0E`) remembers the lean (`tilt.h`) and leads each picture from the last one to the new one. It is on even with `smoothanim=0`, because it repairs something the mod broke.

These places are only read for drawing, effects, sounds and markers; no use in the game rules was found. The log's `movement:` line should say about 100%.

## Dynamic camera (0.6, changed in 0.7)

Modelled on League of Legends' Dynamic Camera (patch 25.24): "New Camera that follows your mouse, with speed settings", plus "Scout Ahead", which frees the camera and snaps back. League has one champion to stay on, an RTS doesn't, so there are two parts (`camera.h`):

- **Moving with the cursor.** Moving the cursor toward the edge takes the view along. In 0.6 the view leaned and went back with the cursor; the user didn't want that, so since 0.7 it stays. Only outward movement counts, for each of the four directions on its own. Coming back has a play of 0.06 of the way to the edge, so a shaky hand doesn't push the view along. Up to 0.9 it started 12% away from the middle and went a quarter of half the visible width; the user found that much too aggressive. Since 0.9.1 the inner 45% are quiet (`dyncamquiet`), it starts gently behind that, goes 15% at the most, and follows more slowly.
- **After an order.** A right click sends a unit to the cursor, then the hand goes back to the unit. For 3 seconds after that click the direction back only reacts at 85% of the way to the edge, so the view doesn't go back with the hand. Any mouse button also stops the view at once (the game takes a click for a drag if the view moves more than 5 units meanwhile). The follow feature of 0.6 (F11) is gone since 0.9.2: the user never used it and doesn't want the camera tied to units. **Don't bring it back.**

Because the view stays, the movement goes into the game's own camera position (view +0Ch), like scrolling does. `OnCameraTick` (`48CD8F`) runs once per drawn frame. `OnBuildCamera` (`48BFCE`) only remembers the camera's matrix, for the directions on the ground.

It holds still:
- while a mouse button is held longer than 0.12 s (selection boxes, turning)
- while the cursor is over the game's buttons or the minimap (`OverButtons`, the same window test the game does before it lets you point at a unit, `69EC11`). Otherwise every trip to the buttons would leave the view a bit further down left.
- in the menu, in film scenes, while paused, and while the game moves the camera itself

Ini: `dyncam`, `dyncamquiet`, `dyncamstrength`, `dyncamspeed`, `quickorders`. Interface: `uisize`, `uisizemenu`, `uisizeheroes`. Picture: `smoothedges`. Start: `skipintro`. Multiplayer: `steam`.

## Zooming out further (0.7)

The game stops the player's zoom at `DefaultCameraMaxHeight` (300), or at the map's own limit. `OnHighest` (`48D376`, `48D386`) multiplies that by `zoomout` from the ini: 180% by default, 230% at most. At about 240% the upper end of the picture would pass the game's view distance of 1800. Film scenes, the starting height and the reset key keep the original limit. The land is there for the whole map and cut to the view, so there are no holes. Only the picture changes, not the simulation, but a player with the mod sees more at once than one without.

The camera's height used to follow hills by a fixed step per drawn frame, so 4 times too fast. It is scaled by time now (`48CA24`, `48CA6A`).

## Smooth effects (0.6)

About 85% of the 1718 effects in the game files are moved by the processor, once per game frame. The draw functions of the particle manager (table at `BC4C70`, slots 40h and 44h) are wrapped: each particle is put between its old and new place, drawn, and put back (`particles.h`). The game never sees the changed positions. Cost: 0.02 ms a frame for 3000 particles, the game's maximum. The other kind (`GpuDraw`) runs on the animation clock and was smooth already. Size and colour still change 30 times a second. Ini: `smoothfx`.

Interface effects are updated even while time stands still, so our extra frames sped them up. Slot 28h is now limited to the stock rate.

**Wheels** turn by a fixed step per drawn frame, so catapults and wagons spun 4 times too fast. `OnWheelStep` (`4CCCD1`) scales that step.

Checked and fine: fading from one animation into the next runs on the millisecond clock. Weapon recoil is counted per drawn frame too, but no unit in the game files uses it.

## Memory (0.4)

`game.dat` was limited to 2 GB (280 to 370 MB left in a match). One bit in its header (byte 310: `0F` to `2F`, "large address aware") raises that to 4 GB. This is the only change to a game file. No check of the file's content was found in the game or its launcher. Undo: copy `backup/game.dat.original` back as `game.dat`. The log's first lines say how much the game may use.

## Known limits

- If the PC can't reach 30 FPS, the game slows down, as it does in stock.
- Size and colour of particles, floating text and building fades still change 30 times a second, as in stock.
- Front wheels steer into a turn faster than in stock.
- Camera shake lasts as long as in stock, but shakes faster.
- The mod is only for BFME2, not for Rise of the Witch-king.

## Test order in the game

1. Main menu and a short skirmish at 60 FPS. The log should show about 60 fps and 5.05 ticks/s.
2. Same at 120.
3. Long skirmish with 8 players, 30 minutes or more.
4. With a friend: both at 60, then 60 and 120, then one side without the mod. Watch for "out of sync".

## Files

- `mod/src/timing.h`: the timing logic, no game code
- `mod/src/patch.cpp`: finds and hooks the places in the game
- `mod/src/counter.h`: the FPS counter
- `mod/src/sharpui.cpp`: swaps in the sharper pictures (UI pack and world pack)
- `mod/src/ground.h`: makes the sharper ground pieces
- `mod/tools/enlarge.h`, `upscale_world.cpp`, `export_world.py`, `make_pack.py`: make the world pack
- `mod/tests/test_ground.cpp`, `bench_sheet.cpp`: ground quality and speed, cost of the larger tree picture
- `mod/src/sharptext.h`: sharpens the letters
- `mod/src/tilt.h`: remembers how units lean
- `mod/src/camera.h`: the dynamic camera's movement
- `mod/src/particles.h`: remembers where particles were
- `mod/src/dllmain.cpp`: the `dinput8.dll` wrapper, settings and log
- `mod/tests/`: a simulated game loop, and a check of the patches against a copy of `game.dat` that is never run
- `mod/build.ps1`: builds everything with Visual Studio
- `backup/game.dat.original`: `game.dat` before the memory change
- `backup/Options.ini.original`: your game settings before I changed the resolution

To remove the mod, delete `dinput8.dll` from the game folder. To undo the memory change too, copy `backup/game.dat.original` back as `game.dat`.

## Left out on purpose

- **Cave troll crash.** In big matches, a troll knocked into the air can crash the game. This is a bug in the game itself. A fix changes the simulation, so every player would need it.
- **Wider view.** Widescreen cuts off a little at the top and bottom. Showing more at the sides instead would be unfair unless everyone has it.

## Credit and licence

The code is our own, but we learned how the game works partly from two GPL-3.0 projects:

- SAGE-Unlocked by TheeHorse: https://github.com/TheeHorse/SAGE-Unlocked
- bfme2-mac by salexpro: https://github.com/salexpro/bfme2-mac

If you give the mod to friends, the safe choice is to license it GPL-3.0 too, credit both and include the source.
