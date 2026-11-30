// SPDX-License-Identifier: GPL-3.0-only
//
// Pad input and frame capture for the PC runner of SCUS-97399: binds the game's copy of the
// controller library to the runtime's implementation, adds scripted button presses and can
// save the presented frame at intervals. Diagnostics for reaching gameplay without a
// person at the keyboard (docs/M2-NOTES.md).
#ifndef PYRRHIC_GAME_SCUS_97399_INPUT_H
#define PYRRHIC_GAME_SCUS_97399_INPUT_H

#include <cstdint>

class PS2Runtime;

namespace pyrrhic::game
{
    void installScus97399Input(PS2Runtime &runtime);

    // Called once per frame, from the override of the game's end-of-frame routine.
    void inputFrameBoundary(PS2Runtime *runtime);
}

#endif // PYRRHIC_GAME_SCUS_97399_INPUT_H
