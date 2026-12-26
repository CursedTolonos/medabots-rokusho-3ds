// Is what the other console has sent possible? See link.h.
#include "global.h"
#include "constants/medals.h"
#include "constants/medaparts.h"

#include "link.h"

#define ATTRIBUTES 27  // entries of gAttributeNames
#define SKILL_TYPES 8  // of gSkillTypeNames
#define ROTATIONS 8    // of gRotationActionMessages
#define LETTERS 79     // those of gFontWidths that have a width; there is no picture of the others
#define TEXT_END 0xFE

bool link_medal_fine(const struct MedalData *medal) {
    u32 i;

    if (medal->graphicId >= MEDAL_COUNT || medal->spriteVariant > 4 || medal->level > 100 ||
        medal->attribute >= ATTRIBUTES || medal->aimSkillType >= SKILL_TYPES || medal->rotationLen >= ROTATIONS ||
        medal->rotationPos >= ROTATIONS)
        return false;
    for (i = 0; i < 8; i++)
        if (medal->rotation[i] >= ROTATIONS || medal->skillLevel[i] > 100 || medal->skillExp[i] > 7)
            return false;
    for (i = 0; i < sizeof(medal->name) && medal->name[i] != TEXT_END; i++)
        if (medal->name[i] >= LETTERS)
            return false;
    return i < sizeof(medal->name);
}

bool link_team_fine(void) {
    u32 i;

    if (!gBattleBots[3].teamState)
        return false;
    for (i = 3; i < 6; i++) {
        const struct BattleBot *bot = &gBattleBots[i];
        if (!bot->teamState)
            continue;
        if (bot->teamState != 3 || bot->gender > 1 || bot->medalId >= MEDAL_COUNT || bot->head >= MEDAPART_COUNT ||
            bot->rightArm >= MEDAPART_COUNT || bot->leftArm >= MEDAPART_COUNT || bot->legs >= MEDAPART_COUNT ||
            bot->teamSlot > 8 || !link_medal_fine(&bot->medal))
            return false;
    }
    return true;
}

bool link_command_fine(unsigned command) { return command <= 6; } // none, three parts, three Medaforces

void link_clean_name(uint8_t *name, int size) {
    int i;

    for (i = 0; i < size; i++)
        if (name[i] >= LETTERS && name[i] != TEXT_END)
            name[i] = 0;
    name[size - 1] = TEXT_END;
}
