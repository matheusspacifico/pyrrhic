// SPDX-License-Identifier: GPL-3.0-only
#ifndef PYRRHIC_GAME_SCUS_97399_INPUT_H
#define PYRRHIC_GAME_SCUS_97399_INPUT_H

#include <cstdint>

class PS2Runtime;

namespace pyrrhic::game
{
    void installScus97399Input(PS2Runtime &runtime);

    void inputFrameBoundary(PS2Runtime *runtime);
}

#endif
