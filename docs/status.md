# Status

- PC test build: menus, battles, home screen, saves, six slots, race / bomb / weekly scenes and areas 0-189 run
  without a crash.
- 3DS build in the Azahar emulator (2127.1.1, New 3DS mode): 234 test scripts of 3000 to 17000 frames run without a crash.
  Their 5038 pictures, game states and sound samples are the same as those of the PC build. In the normal build,
  touch, buttons, Circle Pad, save slots, saving, loading and fast forward were tried by hand.
- Real console: played on a New 3DS, where it seems to work fine. Not measured there: `speed.txt`, sleep mode and the
  return from the HOME Menu.

- The .cia: `ctrtool --verify` finds all hashes good. Installed in Azahar it starts without a ROM (and says what to do),
  reads the ROM, saves, and starts again from the save. Ten of the test scripts and two parts of the story gave the same
  pictures, states and sound as on the PC. It shares no run of more than 21 bytes with the ROM, and those are number
  sequences and address tables.

Checks worth repeating after changes:
- struct layouts of the PC and the 3DS build have to be the same (DWARF sizes and offsets). `double` members need
  `packed, aligned(4)`: the ARM ABI would align them to 8 bytes.
- `-fsanitize=alignment` on the PC build shows misaligned accesses.
- no `__aeabi_idiv*` / `__aeabi_uidiv*` may be left in the game's objects (dividing by zero has to give 0).
- the pictures of `make -C platform/3ds TEST=1` in an emulator have to be the same as those of the PC build.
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

- Event flag 29908: script 157 sets it at the start of the last chapter and after the ending. The table ends at 0x5DC
  bytes; on the GBA the write lands in the 32 KiB repeat of the internal memory, in Medal 25's record. `event_flags_with`
  (`map_objects.c`) does the same. The guard behind each memory region of the PC build is 64 KiB wide to catch such writes.

The game passes null pointers to the BIOS functions, which ignore them on the GBA; `gba_bios.c` has to do the same.
