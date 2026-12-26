// Which of the two games is played. Both run with the same code, see rom.c.
#ifndef GUARD_VERSION_H
#define GUARD_VERSION_H

enum GameVersion { GAME_ROKUSHO, GAME_METABEE, GAME_VERSIONS }; // GAME_VERSIONS: none of them
extern enum GameVersion gGameVersion;
#define METABEE (gGameVersion == GAME_METABEE)

#endif
