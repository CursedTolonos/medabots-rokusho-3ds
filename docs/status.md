# Status

- PC test build: menus, battles, home screen, saves, six slots, race / bomb / weekly scenes and areas 0-189 run
  without a crash.
- 3DS build in the Azahar emulator (2127.1.1, New 3DS mode): 234 test scripts of 3000 to 17000 frames run without a crash.
  In version 1.0 their 5038 pictures, game states and sound samples are the same as those of the PC build. In the normal build,
  touch, buttons, Circle Pad, save slots, saving, loading and fast forward were tried by hand.
- Real console: played on a New 3DS, where it seems to work fine. Not measured there: `speed.txt`, sleep mode and the
  return from the HOME Menu.

- The .cia: `ctrtool --verify` finds all hashes good. Installed in Azahar it starts without a ROM (and says what to do),
  reads the ROM, saves, and starts again from the save. Ten of the test scripts and two parts of the story gave the same
  pictures, states and sound as on the PC. It shares no run of more than 21 bytes with the ROM, and those are number
  sequences and address tables.

Drawing, from version 1.2 on: the graphics chip makes the pictures larger and puts both screens together
(`platform/3ds/gpu.c`). The bottom screen is a layer that is only drawn anew where something changed
(`port/src/ui/canvas.c`); the moving pattern behind it is drawn by the chip.
- PC build, which puts the same layer together without a graphics chip: 309 recordings and scripts, 5.6 million frames,
  go through the same game states as version 1.1 and give the same pictures, apart from the corrections to Robattles, the
  vehicle list and Yes / No described below. Before those corrections every picture was the same, also in 180 runs with
  forced redraws or with pictures left out.
- Azahar, New and old 3DS mode, nine runs of 12000 frames: same states and sound as version 1.1. Colours that the chip mixes
  are up to one step (of 64) different on the top screen, and up to two steps (of 32) brighter in the menus, because the
  processor always rounded down. Dots that are not mixed are the same.
- If the chip's library does not start, the processor does it all as before; those pictures are the same as in 1.1.
- citro3d takes over the display's interrupt after each visit to the HOME Menu. `main_loop` in `platform/3ds/main.c` takes it
  back; without that the game would stand still.
- Work per picture at the New 3DS's clock, without the second core, in Azahar (it knows no cache misses and does not count
  the chip's own time): 5.4 ms before, 2.6 ms now while walking; menus 5.9 and 2.6 ms.
- Old 3DS mode, with the processor at 60, 42 and 30 % of what Azahar allows, as it is not known which one is closest to a
  real console: walking 59, 43 and 26 pictures a second (29, 19 and 13 before) at 97 to 98 % of the game's speed.
  `make SPEED=1` builds the program that measures this.
- Real console: version 1.2 was played on a New 3DS XL and works.
- Real old 3DS: a player's `speed.txt` of version 1.3 (issue 1) has 84,050 frames, about 23 minutes, with 2,724 pictures left
  out: about 58 of 60 a second. The sound had 28 gaps; the longest frame took 401 ms.
- The same player's `speed.txt` of version 1.4 has 50,743 frames, about 14 minutes, with 198 pictures left out: 59.8 of 60 a
  second. The sound had 6 gaps; the longest frame took 126 ms. The work per frame was 4.8 ms of 16.7, without a second core.
  This cannot be compared with the 16.7 ms that version 1.3 gives: up to then the time spent waiting for the display was
  counted as work. The player also says that the +Control Pad works in Robattles now.

Less work, from version 1.4 on, because a New 3DS got hot after an hour of version 1.3:
- The game's picture (`port/src/ppu.c`): each line has a key made of all that it is drawn from, and only lines with a new key
  are drawn. A screen on which nothing is new is not sent to the display again. Rows of tiles are looked up once for their
  eight lines, and see-through backgrounds are mixed directly instead of being drawn on their own first.
- The sound chip (`port/src/apu.c`): each channel is calculated for a stretch of up to 64 samples, as nothing but the FIFOs can
  change within it.
- Memory (`platform/3ds/gpu.c`): only what the graphics chip reads is written back from the processor's cache. Before, citro3d
  emptied the whole cache after each picture.
- The clock (`platform/3ds/main.c`): a New 3DS runs at 268 MHz with its second-level cache, and at 804 MHz only while loading,
  during fast forward and link play, and for some seconds when a frame takes long. `speed.txt` says how much of the time.
- Work per frame at 268 MHz without the second core, in Azahar (no cache misses, so nothing of the third and little of the
  fourth point can be seen there), version 1.3 and now: walking 9.0 and 2.9 ms, Robattles 8.4 and 2.9, menus 8.9 and 5.1.
- PC build: 309 recordings and scripts of Rokusho Version (5.6 million frames) and 77 of Metabee Version (700,000 frames) give
  the same pictures and states as version 1.3, frame by frame, and the lines that are handed to the graphics chip were always
  all that had changed. 78 recordings (700,000 frames) have the same sound, sample by sample.
- Azahar: 90 pictures of both screens, taken while a script went through the title, menus, the field and a Robattle, are the
  same as those of version 1.3 dot by dot, apart from the version number; so are the states and the sound. The clock went up
  and down as it should; whether it does on a console, an emulator cannot tell.
- First try of a test version on a real New 3DS (2026-12-29): it did not seem to get hot. 67 of 100 frames ran at the slow clock
  with 4.6 ms of work, but 4,387 of 50,278 frames were late with hardly any work, so as many pictures were left out.
- The reason, which was in the older versions too: before drawing, the port waited for the top screen's refresh until both
  screens showed their last picture, but each screen changes at its own refresh. When the bottom one came later, the wait was a
  frame too long, and the clock control took it for work. Now it looks at both screens every quarter of a millisecond, and
  waiting does not speed up the clock. In Azahar, where both screens refresh together, a bottom screen that is 1 ms late was
  simulated: 1,604 of 3,199 frames late before, 10 now, and also 10 with 4, 8 and 12 ms.
- `speed.txt` of the version with this change from the same console: 14 of 17,392 frames late, none of them with little work;
  76 of 100 frames at the slow clock with 4.3 ms of work.

Fewer stutters and gaps in the sound, from version 1.5 on. The sound that is queued lasts about 58 ms, so a longer frame can
be heard. Three things took that long on an old 3DS:
- Saving (`platform/3ds/main.c`): five steps on the SD card, during which the game stood still. Now a thread writes the save
  and the game goes on. Whatever needs a file meanwhile waits for it, and so do the HOME Menu, sleep mode and closing the game.
- Entering an area (`port/src/ui/area_map.c`): the whole area map is drawn in one frame. Now it is made from squares of 8x8
  dots, and a square that was seen before is copied.
- The start of a Robattle (`port/src/ppu.c`): the picture dissolves into blocks, and this took a division for each dot of
  four backgrounds, which the 3DS's processor has no instruction for. Now each block is filled at once, and the lines of a
  block are drawn once.
- Azahar, old 3DS mode, longest frame of each, version 1.4's way and now: entering an area 83 and 22 ms, the start of a
  Robattle 51 and less than 14 ms. Azahar's SD card answers at once; with 25 ms added to each step, a save took 351 ms and
  left a gap in the sound, and now neither it nor any other frame near it is among the longest eight (13 ms).
- Also in Azahar, with a slow card: a save that is still being written when the game is closed or the HOME Menu opens is
  complete afterwards, byte for byte the one of the PC build. If the card refuses it, the old save stays and `log.txt` says so.
- `speed.txt` now lists the eight longest frames and the first eight gaps in the sound, with what the game was doing. Fast
  forward and the start no longer count as gaps, so the number is lower than in version 1.4 for that reason too.
- PC build: 422 recordings and scripts (13.8 million frames, 1 million of them of Metabee Version) give the same pictures,
  states, sound and saves as version 1.4. With the change to the TOWN MAP button described below, 415 of them (12.1 million
  frames) were compared again: only that button looks different, and a recording that stopped version 1.4 now goes on.
- Link play between two PC copies, four runs with Robattles and trades: version 1.5 with itself, with version 1.4, and Rokusho
  Version with Metabee Version; both sides saw the same Robattles.
- Real console: version 1.5 was played on a New 3DS and works. Its times have not been measured on a real console yet.

The TOWN MAP button, up to version 1.4: 27 areas are not on the Town Map (the river, the sewer, the Rubberobo base, the ant
colony and the Kodine Kingdom). The game's item menu refuses the map there, but the button on the bottom screen opened it, and
the program read a name that does not exist and stopped. Version 1.5 asks the game's own rule (`item_get_use_result`), so the
button is dark there, and also while a scene forbids the map. On the PC build a tap on the button was tried in all 190 areas of
both games: version 1.4 stopped in these 27, version 1.5 in none, and the map opens in the 160 areas where the game allows it.

The +Control Pad in Robattles, from version 1.4 on (`steer` in `port/src/ui/touch.c`): the game has its commands on a ring and
the choices of Medaparts and Medaforce on a cross, but the bottom screen shows blocks of buttons. Up to version 1.3 the
directions still fitted the ring and the cross, so Left led to the right arm at the top right. Now a direction leads to the
button that lies there, and Left and Right also choose between Yes and No where these are side by side. The game gets the
direction that it expects, as with touch, so consoles with older versions can still be linked. Checked with 3,792 random
presses against a model of the blocks. Recordings of button presses from before need a build with `EXTRA=-DGBA_DIRECTIONS`.

Two games, from version 1.3 on: the decompilation is the one of Rokusho Version. Compared with it, 3,534 of the 3,552 functions
of Metabee Version are the same apart from addresses; the others differ in constants (title screen, intro, the Medabots Weekly
lecture, the first Medabot), which `METABEE` in `port/include/version.h` chooses. Memory, saves and the link are the same. The
data comes in the same order, 32 or 36 bytes further up, and about 28 KB of it are different (texts, scripts, some of the
wild Robattles). `port/src/rom.c` moves a Metabee ROM image to Rokusho Version's places when it is loaded and corrects its
20,000 pointers (`port/generated/rom_pointers.c`), so the same program plays it.
- The result is the same as that of a second converter that works in another way (PC, every word of the data).
- Rokusho Version: 309 recordings and scripts give the same pictures and states as version 1.2, frame by frame.
- Metabee Version on the PC: the whole story from New Game to the staff roll, with every Robattle won by playing (4.9 million
  frames, 22.8 hours of play time), and 238 test scenes. Not tried: the side quests on their own, and the story in an emulator.
  Saving, starting again and going on from the save works.
- In Azahar: eight Metabee recordings and scripts (75,000 frames) give the same places, states, sound and saves as on the PC;
  colours are up to two steps (of 32) apart, as in Rokusho Version. Tried there as well: both ROMs, only one, none, a
  changed one and another game, as `.3dsx` and with both ROMs as `.cia`.
- Link play between two PC copies, up to 3 % of the datagrams lost: Rokusho with Metabee (24 Robattles, 18 trades, 12 Medal
  gifts) and Metabee with Metabee (12, 9 and 6). Both sides were the same at every step, and what was saved was still there
  after starting again.
- Real console: version 1.3 starts both games on a New 3DS, and a few minutes of each were played. Not tried there: more of
  Metabee Version, and link play between the two games.

The folder on the SD card is `/3ds/medabotsRM/` from version 1.3 on; before, it was `/3ds/medabots-rokusho/`. ROMs, saves and
notes in the old one are moved at the start (`move_old_files` in `platform/3ds/main.c`), but never onto a file that is already
there: `rename` of the 3DS library would replace it. Tried in Azahar with three saves, both ROMs and a second start; the saves
were the same afterwards, and of two saves with the same name both were still there.

The logo in the HOME Menu is a 3D model from version 1.3 on (`platform/3ds/banner.cgfx`, written by `tools/model_banner.py`):
- The HOME Menu turns the whole model around the upright axis. What should face the player hangs on a bone of its own that is a
  billboard and has the flags to calculate its matrices; on the root this has no effect on the other bones.
- Pictures in the file have to start at a multiple of 128 bytes, or the HOME Menu can freeze. The script does this for all data.
- The limit is 512 KB unpacked; the logo has 201 KB and 1,940 triangles. There is no animation of its own in it.
- An emulator does not show it. A second reader, written apart from the one that makes the file, went through all pointers and
  name lists of the packed file and drew the model from it.
- Real console: it works in the HOME Menu of a New 3DS.

Checks worth repeating after changes:
- struct layouts of the PC and the 3DS build have to be the same (DWARF sizes and offsets). `double` members need
  `packed, aligned(4)`: the ARM ABI would align them to 8 bytes.
- `-fsanitize=alignment` on the PC build shows misaligned accesses.
- no `__aeabi_idiv*` / `__aeabi_uidiv*` may be left in the game's objects (dividing by zero has to give 0).
- the pictures of `make -C platform/3ds TEST=1` in an emulator have to be the same as those of the PC build, apart from the
  mixed colours (see above).
- `host -d 4` (draw every fourth frame) has to go through the same game states as `-d 1`.

Vehicles: driving, the horn, the refusals and leaving the car where it is not allowed; the Silver Locket; flights to
all nine places, by touch and by buttons, and cancelling one; diving in eight areas, with room changes and a battle.
Story scenes with them (the save state set to the right chapter, Robattles won by the test): getting each one, the
crossing from the Docks to Medabot Island with the scenes before and after it, the flight to Fiyun, the way there and
back with the Silver Locket, water taxis, jets and the ocean dive, the pond under the castle, the roller coaster, the
crash of Fiyun, all three endings, the Town Map in its three forms, swimming over all 15 borders between two areas,
and the car driven onto 94 story tiles.

Bottom screen during a Robattle: the panel shows one Medabot of the own team. While a command is chosen it is the one
that gets the command, during the action it is the one that acts or is hit (`shown_bot` in `port/src/ui/ui.c`).
Before, it stayed on the Medabot that got the last command, so damage to the other two only showed up a turn later.
Measured with `host -l 1` (`platform/host/live.c` reads the finished picture and compares it with the game's memory)
in all 281 Robattles of the story: of 928 changes of a part's life 916 are on the screen within one frame, the other
12 within 81 frames (one attack that hits several Medabots; they are shown one after the other). Before, 297 of 789
came late, half of those by more than 20 seconds, and 65 were never shown. In the 637 Robattles of the side quests:
1782 of 1811 within one frame, the other 29 within 81 frames. Outside of Robattles money, play time, names, the marker
and the area map were right in every check, after a room change from the next picture on. The area map is a still
picture: water and lights do not move on it.

Top screen during a Robattle: the game's own menu (ring, part list, name panel) is hidden there. The picture is drawn
after the game has built the sprites of the next one, so `screen_sprites` settles which ones to hide when they are copied.
Up to version 1.1 the new list was used for the old picture: in about 9 of 100 pictures while a command was chosen, parts
of the ring showed up or a Medabot was missing, and the panel stayed for a moment after Status. The vehicle list had the
same fault.

Yes / No by touch: up to version 1.1 the game's own cursor stayed on the other answer, and the buttons changed to Back and
OK as soon as one was touched. Now the cursor moves along and the answer stays lit until the game has closed the question.

The whole story, from New Game to the staff roll and the free play after it: 52 recordings of button presses, one after
the other, each starting from the save the one before made in the game (3.87 million frames, 18 hours of play time, 281
Robattles, all won). A program chose the buttons. It tried each Robattle on a copy of the running game first and played
the best line; where none won it changed parts or trained. No memory was changed, no scene or battle skipped.
Played back in the emulator, the recordings give the same pictures, game states, sound and saves as on the PC.

Side quests: the scenes hold 775 commands that give, take, sell or start something (Robattles, parts, items, Medals,
money, shops, races). The story runs about 300 of them. More than 140 further recordings, played the same way from the
story's saves and from the free play after the staff roll, bring that to 636, with the vault at the end of the part
collection, flights with the Wings of Wind, the way to Kodine with the Silver Locket, shopping with money from sold
parts and renaming Medals. The other 139 (the other answer or the other version of a scene, ways that shut each other
out, what needs every Medal) were started directly at their place in the scene, on the PC only. With them all 150
different Robattles, 15 shops and 8 races have run without a crash. 68 of the recordings (3.97 million frames), which
together with the story hold all 636, were played back in the emulator as well: 1346 pictures, the game states, sound
and saves are the same as on the PC. Link play and collecting every Medal were not part of it.

Link play: `port/src/link.c` takes the place of the cable. The GBA games exchanged one packet of 4 bytes per frame, and the
link menu, trades and Robattles rely on it. A frame here only starts when the other console's packet from three frames
before is there; datagrams repeat what has not been confirmed. `platform/3ds/link.c` sends them over local wireless
(UDS), `platform/host/link.c` between two PC copies, with losses and delays on request, and `platform/net/internet.c`
over the internet on both.
- Two PC copies: more than 30 Robattles of four saves with random commands. The life of all parts, the Medaforce and the random
  numbers were the same on both sides at every step, also with 10 % of the datagrams lost and up to 20 ms delay. Nine
  part trades and six Medal gifts changed exactly what they should, and were still there after saving and starting again.
- The connection cut, one console reset or closed at ten moments each (menu, trades, Robattle): the other one always
  shows the error and gets back to the title. An interruption of two seconds is bridged.
- Two consoles in the Azahar emulator, with a relay between them that can lose packets: searching, cancelling, trades,
  Medal gifts, both kinds of Robattle with 10 % loss (521 steps, the same on both), a reset and linking again. At
  normal speed about one datagram per frame is sent, 2 to 7 of about 4200 frames came late, and the consoles found each
  other in 4 to 16 seconds (four links).
- With delays of 2, 3, 5 and 8 frames all of it works; with 12 the games lose each other.
- Not tried: local wireless between two real consoles.
- `log.txt` gets a line when the consoles have found each other and when a link ends, and one with the wireless calls that
  were made and the last error.

Over the internet: each console asks two STUN servers for its outside address and port. A code holds both, the last part of
the address on the home network and four check bits, 60 bits in all, mixed so that a wrong character is noticed. Both consoles
send to the other one's address at the same time, which opens the way through most routers. If both have the same outside
address, they also try each other on the home network, at the ports 47810 to 47813. The console of player 1 then measures how
long a datagram takes there and back and chooses the delay: 3 frames up to 70 ms, 5 up to 120 ms, else 8. (Measured at 60
frames a second with 2 % loss: 3 frames keep full speed up to about 45 ms one way, 5 up to 70, 8 up to 110.)
- Two PC copies, each in a network of its own behind a simulated router: 12 of 14 combinations of routers connect,
  including both consoles in one home. A router that uses another port for each partner only works if the other side's
  router is not strict; two that don't fit are told so.
- Trades, Medal gifts and Robattles over these networks with up to 105 ms one way and up to 5 % loss, and the 40 cut, reset and
  closed connections from above. Also: connecting 20 seconds later than the other one, cancelling, the same codes a
  second time, no network, no answer from the servers, Wi-Fi off and on, an address or port that changes.
- Two consoles in the Azahar emulator with real sockets: a trade, a Medal and both kinds of Robattle (1053 steps, the same on
  both), and trades at normal speed with the public servers.
- A New 3DS and the Azahar emulator on a PC, both in one home network (26 December 2026): Robattle, trading, and saving at
  the end. In one link of ten minutes 9 of 36305 frames waited more than 16 ms for the other console, the longest 66 ms;
  the New 3DS needed 12.3 of 16.7 ms per frame.
- A New 3DS and a New 3DS XL, in two homes far apart (December 2026): works. No measurements from there. Not tried yet:
  Rokusho Version with Metabee Version on real consoles.

What the other console sends is checked before the game looks anything up with it (`port/src/link_check.c`): Medals, teams,
parts, names, commands, the menu and the prize gauge. The Game Boy Advance game trusts it all, and a changed game at the
other end could make it crash. Something impossible ends the link with the game's own error screen. Tried with a PC copy that
sends wrong values on purpose: 92 linked rounds, and the other copy never crashed or stopped.

The reset with A + B + Start + Select crashed in v1.0 (the sound memory is cleared before the frame that follows); the
error screen of the link needs the same reset.

- Event flag 29908: script 157 sets it at the start of the last chapter and after the ending. The table ends at 0x5DC
  bytes; on the GBA the write lands in the 32 KiB repeat of the internal memory, in Medal 25's record. `event_flags_with`
  (`map_objects.c`) does the same. The guard behind each memory region of the PC build is 64 KiB wide to catch such writes.

The game passes null pointers to the BIOS functions, which ignore them on the GBA; `gba_bios.c` has to do the same.
