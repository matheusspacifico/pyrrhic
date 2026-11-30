// SPDX-License-Identifier: GPL-3.0-only
#ifndef PYRRHIC_GAME_SCUS_97399_FILES_H
#define PYRRHIC_GAME_SCUS_97399_FILES_H

class PS2Runtime;

namespace pyrrhic::game
{
    // Answers the commands SCUS-97399 addresses to its own IOP module (files and streams)
    // on the EE side. Call once from the game's override.
    void installScus97399FileService(PS2Runtime &runtime);
}

#endif
