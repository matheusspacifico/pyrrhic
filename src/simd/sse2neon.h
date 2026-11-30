// SPDX-License-Identifier: GPL-3.0-only
//
// Not sse2neon. PS2Recomp's headers include "sse2neon.h" when USE_SSE2NEON is defined; with
// src/simd on the include path that resolves to this file, which supplies the scalar
// implementation instead. Lets the unmodified headers build without SSE or NEON.
#ifndef PYRRHIC_SIMD_SSE2NEON_REDIRECT_H
#define PYRRHIC_SIMD_SSE2NEON_REDIRECT_H
#include "scalar128.h"
#endif
