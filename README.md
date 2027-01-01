# Medabots: Rokusho and Metabee Version for Nintendo 3DS

A native 3DS port of the two Game Boy Advance games, built from the C decompilation of Rokusho Version. It is not an
emulator, and it runs on the New 3DS and on the older models. One program plays both: it takes the game whose ROM you
have, and asks which one to play if you have both. The game plays on the top screen; the map and every menu are on the
bottom screen and work by touch.

[**Download the latest version**](https://github.com/CursedTolonos/medabots-rokusho-3ds/releases/latest) ·
[Report a problem](https://github.com/CursedTolonos/medabots-rokusho-3ds/issues)

**New in version 1.5:** the game and its music go on while it saves, entering an area and starting a Robattle
stutter much less, and a crash is gone. Up to version 1.4, TOWN MAP on the bottom screen can stop the game in places that are
not on the map (the river, the sewer, the Rubberobo base, the ant colony and the Kodine Kingdom), so please update.

**You need your own copy of the game**, one version or both. No ROM, graphics, sound, text or data of the game are included in the source
or in the downloads. The port reads them from your ROM each time it starts.

| | | |
| --- | --- | --- |
| ![Walking, with the area map below](docs/screenshots/1-walking.png) | ![Town Map](docs/screenshots/2-town-map.png) | ![Choosing a part in a Robattle](docs/screenshots/3-commands.png) |
| ![A Robattle, with the parts of the own Medabot below](docs/screenshots/4-robattle.png) | ![Building Medabots](docs/screenshots/5-medabots.png) | ![Medaparts shop](docs/screenshots/6-shop.png) |

## What it does

- Two screens: area map, Town Map, Medabots, Medals, Medaparts, items, vehicles and saving are on the bottom screen.
- In a Robattle the bottom screen has the commands and shows the life of your parts as it changes.
- Touch works everywhere; the buttons still do too.
- The top screen is filled: the picture is 1.5 times as large, and while walking you see a little more to both sides than
  on the Game Boy Advance.
- Saving happens in the background: the game and its music do not stop for it (from version 1.5 on).
- Areas and Robattles start with much shorter pauses, which helps the older models most (from version 1.5 on).
- A New 3DS runs at its slow clock most of the time, which keeps it cooler and saves battery (from version 1.4 on).
- Fast forward and six save slots. Saves are ordinary 8 KB files, the same as emulators use.
- Rokusho Version and Metabee Version, each with saves of its own.
- Trades and Robattles with another player, next to you or over the internet, instead of the link cable (experimental,
  see below). Rokusho and Metabee players can play with each other.
- Installs to the HOME Menu (`.cia`) or runs from the Homebrew Launcher (`.3dsx`).

## Setting it up

You need a console of the 3DS family with custom firmware (Luma3DS) or the Homebrew Launcher:

- **New 3DS, New 3DS XL, New 2DS XL**: runs best here.
- **3DS, 3DS XL, 2DS**: works too, from version 1.2 on. On a player's older 3DS, version 1.4 showed 59.8 of 60 pictures
  a second (version 1.3: about 58). It has been tested less there than on a New 3DS, so please
  [tell how it goes](https://github.com/CursedTolonos/medabots-rokusho-3ds/issues), with `speed.txt` from the game's folder.

1. Download the `.zip` from the releases page and copy the folders inside `sd-card` to the root of the SD card.
2. Put your ROM into the folder `/3ds/medabotsRM/`. The name does not matter as long as it ends in `.gba`. Only
   the unchanged originals work:
   - **Medabots - Rokusho Version (USA)**, SHA-1 `c4572428ea97b302f699a3b4eba2a1f0e87c1c9c`
   - **Medabots - Metabee Version (USA)**, SHA-1 `ca185b65ab50ef89a10c8db00d9cd76626b81610`

   With one of them, that game starts right away. With both in the folder, a screen asks at each start which one to play:

   <img src="docs/screenshots/7-two-games.png" alt="Choosing between Rokusho Version and Metabee Version" width="280">
3. For sound the console needs `/3ds/dspfirm.cdc`. Most consoles with homebrew have it. If not, the game says so;
   Luma3DS can create it (L + Down + Select, Miscellaneous options, Dump DSP firmware).
4. Choose how to start it:
   - **From the HOME Menu** (custom firmware only): open FBI, go to SD, `cias`, `medabotsRM.cia` and choose
     Install. The game then has its own icon, and the `.cia` file can be deleted.
   - **From the Homebrew Launcher**: start `medabotsRM`. Nothing has to be installed.

Both are the same program and use the same folder, so they share the ROM and the saves. Deleting the installed title
leaves that folder alone.

**Updating:** copy the folders from the new `.zip` over the old ones; ROM and saves stay. If you start the game from the
HOME Menu, also install the new `.cia` with FBI, because copying it does not change the installed game. `speed.txt` in the
game's folder says which version ran last (from version 1.1 on).

**Updating from version 1.2 or older:** the folder was called `/3ds/medabots-rokusho/` then. ROM and saves in it move to
`/3ds/medabotsRM/` by themselves when the new version starts. A file stays where it is if the new folder already has one of the
same name. When the new version runs, the old folder can be deleted; the older program in it would not find the ROM any more.

Icon, jingle and the turning 3D logo of the installed title were made for this port (`tools/draw_home_menu.py` and
`tools/model_banner.py`).

## Controls

| Button | |
| --- | --- |
| Touch | buttons, lists, map places, battle commands |
| Circle Pad, +Control Pad | move |
| A, B, L, R, Start, Select | as on the Game Boy Advance |
| ZR, held | fast forward |
| ZL | fast forward on / off |

**The buttons on the bottom screen are dark at the start of the game.** That is how the game works: there is no menu, and
no saving, until Ikki gets his Medawatch, about five minutes in. Later they are dark only while a scene is running, and
Town Map and Vehicle until you own a map or a vehicle.

## Saves

The title screen has six save slots: touch one, or use L and R. The files are in `/3ds/medabotsRM/`:
`rokusho.sav` for slot 1, `rokusho-2.sav` to `rokusho-6.sav` for the others; Metabee Version has six slots of its own,
`metabee.sav` to `metabee-6.sav`. They are ordinary 8 KB save files, the same as emulators use, so an existing save can be
copied there under one of these names.

## Link play (experimental)

Two consoles with this port can do what two Game Boy Advances did with a link cable: Robattles just for fun, Robattles
for a Medapart, trading Medaparts and giving Medals. It does not matter whether the two play the same game or one plays
Rokusho Version and the other Metabee Version. Each console needs its own copy of its game's ROM, and both need the same
version of this port.

1. In the game, both players talk to the woman of the Medafighter's Network, who stands in several shops, and choose Yes.
2. The bottom screen asks where the other player is.
   - **Next to you** uses the 3DS's local wireless, without internet or access point. It then looks for the other
     console, which can take up to 20 seconds or so.
   - **Far away** goes over the internet. The bottom screen shows your code of 12 characters. Tell it to your friend, enter
     theirs, and both choose **Connect**. The code stays the same as long as your router keeps the connection open, so
     exchange new ones each time you play.
3. In the menu that comes up, either player can choose. **Disconnect (Save)** ends the link and saves. Whatever was
   traded is only kept if both players save there.

About the internet way:

- **Your code contains your internet address.** Only give it to the friend you want to play with, and don't post it.
- The consoles talk to each other directly; this project has no server. To find out its own address, each console asks two
  public STUN servers, one of Cloudflare and one of Google. They see the address, but nothing about the game.
- It doesn't work with every router. If both codes are right and nothing happens for half a minute, one of the two networks
  probably doesn't allow it. Mobile hotspots, guest networks and VPNs often don't.
- It also works between two consoles in the same home, and with a console in the Azahar emulator that runs this port.
- The farther apart you are, the later the game reacts to buttons while linked: 3 to 8 frames.

While two consoles are linked, fast forward, the HOME Menu and sleep mode are off. If the connection breaks for more than
five seconds the game says so and goes back to the title screen, as on the Game Boy Advance; what was not saved is lost.

What has been tried so far, over the internet way: a New 3DS and a New 3DS XL in two homes far apart, and a New 3DS and a
console in the Azahar emulator in one home. Not tried yet: **Next to you** on real consoles, and Rokusho Version with
Metabee Version on real consoles.
Please make a copy of your save first, and
[tell how it went](https://github.com/CursedTolonos/medabots-rokusho-3ds/issues).
`log.txt` in the game's folder says how each link went; please add it from both consoles.

## How it was tested

It has been played on a New 3DS, a New 3DS XL and, by a player, on an older 3DS. Version 1.5 has been tried on a New 3DS, but
its shorter pauses have only been measured in an emulator so far, not on an older console. In the Azahar emulator and in a Linux
test build, recordings of button presses went through the whole story, from New Game to the staff roll, and through the
side quests; both gave the same pictures, sound and saves. Details are in [docs/status.md](docs/status.md).

Metabee Version is new in version 1.3. In the Linux test build, recorded button presses went through its whole story, from New
Game to the staff roll. On a real console (a New 3DS) only a few minutes of it have been played so far. Please
[report](https://github.com/CursedTolonos/medabots-rokusho-3ds/issues) anything that looks wrong.

If it feels slow, look at `speed.txt` in the game's folder. It is written after each save and when the game is closed:
the time that a frame takes (it has to stay below 16.7 ms), how many pictures were left out to keep the pace, gaps in the
sound, and on a New 3DS how much of the time the processor ran at its slow and at its fast clock. From version 1.5 on it also
says where in the game the longest frames and the gaps were. The numbers do not include fast forward. Please add it when you
report a problem.

## What does not work

- Link play with a Game Boy Advance or an emulator that plays the original game.
- Other versions of the games (Europe, Japan) and patched ROMs.
- Collecting every Medal has not been tried out.

## Building

No ROM is needed to build.

- 3DS: `make -C platform/3ds -j` with devkitPro's `3ds-dev` packages. The result is
  `build/3ds/medabotsRM.3dsx`.
- 3DS title for the HOME Menu: `make -C platform/3ds -j cia`. This also needs
  [makerom](https://github.com/3DSGuy/Project_CTR) and [bannertool](https://github.com/carstene1ns/3ds-bannertool);
  if they are not in the search path, add `MAKEROM=... BANNERTOOL=...`.
- Test version for Linux, without a window: `make -C platform/host -j`. It plays scripts of key presses and taps
  and writes pictures; the options are at the top of `platform/host/main.c`.
- Test version for an emulator: `make -C platform/3ds -j TEST=1`. It plays the same scripts, see
  `platform/3ds/test_run.c`, so its pictures can be compared with those of the Linux version.

`game/` is the decompilation with changes for modern compilers, `port/` the shared part of the port (picture,
sound, saves, bottom screen), `platform/` what differs between the 3DS and the PC.

## Credits

- The rommer-gba contributors, for the
  [decompilation of Medabots: Rokusho Version](https://github.com/rommerhacks/medabots-rokusho) (MIT licence, in
  `game/LICENSE`).
- [Twin Embers](https://github.com/alex61194/twin-embers) and
  [Emerald 3DS](https://github.com/ZallaxDev/emerald-3ds), for the idea of moving maps and menus to the bottom screen.
- [Meda2 ReCore](https://github.com/jvsdm/Meda2ReCore) by jvsdm, for the idea of fast forward and save slots.
- [pycgfx](https://github.com/skyfloogle/pycgfx) by skyfloogle, the tool that writes the 3D logo in the HOME Menu's format.

No code or graphics of Twin Embers, Emerald 3DS and Meda2 ReCore are used. The graphics on the bottom screen are put together from
the player's own ROM while the game starts.

This port was made with the help of Claude.

Medabots is a trademark of its owners. This project is not connected with them.
