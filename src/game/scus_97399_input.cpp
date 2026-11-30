// SPDX-License-Identifier: GPL-3.0-only
#include "scus_97399_input.h"

#include "game_overrides.h"
#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"
#include "runtime/ps2_memory.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace pyrrhic::game
{
    namespace
    {
        // The game's statically linked controller library (the "pad2" variant) and the
        // vibration library on top of it. Their own code goes through the controller-bus
        // service, which is not available (scus_97399.cpp), so the game never sees a
        // controller. The runtime implements the same calls on the host keyboard/gamepad.
        // Addresses from the analyzer's SDK signature scan.
        //
        // The runtime's versions are NOT bound at start-up. Measured: with them (or with any
        // quick answer) in place while the game boots, its main thread gets ahead of its own
        // loading and looks up an object that does not exist yet; the original calls block
        // long enough to hide that. So the original routines stay until frame
        // g_padFromFrame; from then on the five routines the game polls every frame are
        // answered by the runtime, on a controller socket opened here on the game's behalf.
        struct Binding
        {
            uint32_t address;
            const char *handler;
        };
        enum PadRoutine
        {
            kPadGetButtonProfile,
            kPadGetState,
            kPadRead,
            kVibGetProfile,
            kVibSetActParam,
            kPadRoutineCount,
        };
        constexpr Binding kPolled[kPadRoutineCount] = {
            {0x0027BAC8u, "scePad2GetButtonProfile"},
            {0x0027BB98u, "scePad2GetState"},
            {0x0027B9F0u, "scePad2Read"},
            {0x0027BF90u, "sceVibGetProfile"},
            {0x0027C010u, "sceVibSetActParam"},
        };
        // Used once, at the switch, to open the runtime's socket; never installed.
        constexpr Binding kCreateSocket = {0x0027B890u, "scePad2CreateSocket"};

        PS2Runtime::RecompiledFunction g_original[kPadRoutineCount] = {};
        PS2Runtime::RecompiledFunction g_hostRoutine[kPadRoutineCount] = {};
        PS2Runtime::RecompiledFunction g_hostCreateSocket = nullptr;
        uint32_t g_padFromFrame = 90;
        int32_t g_hostSocket = -1;
        bool g_switched = false;

        // Digital buttons as the controller reports them (a cleared bit is a pressed button).
        struct ButtonName
        {
            const char *name;
            uint16_t mask;
        };
        constexpr ButtonName kButtons[] = {
            {"select", 0x0001u}, {"l3", 0x0002u}, {"r3", 0x0004u}, {"start", 0x0008u},
            {"up", 0x0010u}, {"right", 0x0020u}, {"down", 0x0040u}, {"left", 0x0080u},
            {"l2", 0x0100u}, {"r2", 0x0200u}, {"l1", 0x0400u}, {"r1", 0x0800u},
            {"triangle", 0x1000u}, {"circle", 0x2000u}, {"cross", 0x4000u}, {"square", 0x8000u},
        };

        struct ScriptedPress
        {
            uint32_t firstFrame;
            uint32_t lastFrame;
            uint16_t mask;
            int stickX; // left stick, -127..127, 0 = centred
            int stickY;
        };

        std::vector<ScriptedPress> g_script;
        uint32_t g_frame = 0;
        uint32_t g_shotEvery = 0;
        uint32_t g_shotFrom = 0;
        uint64_t g_padReads = 0;

        // PYRRHIC_PAD_SCRIPT: comma-separated "frame:buttons[/frames]" items, e.g.
        // "300:start,420:cross/10,600:lx+100/120". Buttons are joined with '+'; "lx+N",
        // "lx-N", "ly+N", "ly-N" push the left stick. The default hold is 8 frames.
        void parseScript(const char *text)
        {
            std::string item;
            auto flush = [&item]()
            {
                if (item.empty())
                {
                    return;
                }
                const size_t colon = item.find(':');
                if (colon == std::string::npos)
                {
                    item.clear();
                    return;
                }
                ScriptedPress press = {};
                press.firstFrame = static_cast<uint32_t>(std::strtoul(item.c_str(), nullptr, 10));
                std::string what = item.substr(colon + 1);
                uint32_t hold = 8u;
                const size_t slash = what.find('/');
                if (slash != std::string::npos)
                {
                    hold = static_cast<uint32_t>(std::strtoul(what.c_str() + slash + 1, nullptr, 10));
                    what.erase(slash);
                }
                press.lastFrame = press.firstFrame + (hold != 0u ? hold - 1u : 0u);
                size_t start = 0;
                while (start <= what.size())
                {
                    size_t plus = what.find('+', start);
                    // "lx+100": the '+' after an axis name belongs to the number.
                    if (plus != std::string::npos && plus >= start + 2 && (what.compare(plus - 2, 2, "lx") == 0 || what.compare(plus - 2, 2, "ly") == 0) && plus - 2 == start)
                    {
                        plus = what.find('+', plus + 1);
                    }
                    const std::string token = what.substr(start, plus == std::string::npos ? std::string::npos : plus - start);
                    if (token.compare(0, 2, "lx") == 0)
                    {
                        press.stickX = std::atoi(token.c_str() + 2);
                    }
                    else if (token.compare(0, 2, "ly") == 0)
                    {
                        press.stickY = std::atoi(token.c_str() + 2);
                    }
                    else
                    {
                        for (const ButtonName &button : kButtons)
                        {
                            if (token == button.name)
                            {
                                press.mask |= button.mask;
                            }
                        }
                    }
                    if (plus == std::string::npos)
                    {
                        break;
                    }
                    start = plus + 1;
                }
                g_script.push_back(press);
                item.clear();
            };
            for (const char *c = text; *c != '\0'; ++c)
            {
                if (*c == ',')
                {
                    flush();
                }
                else if (*c != ' ')
                {
                    item.push_back(*c);
                }
            }
            flush();
        }

        // The runtime's read first (host keyboard/gamepad), then the script on top. The
        // block is: two bytes of buttons, right stick x/y, left stick x/y, pressures.
        // Opens the runtime's controller socket (port 0, slot 0). The parameter block
        // (option, port, slot, number) is built just below the guest stack pointer.
        void openHostSocket(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            g_switched = true;
            const __m128i a0 = ctx->r[4];
            const __m128i a1 = ctx->r[5];
            const __m128i v0 = ctx->r[2];
            const uint32_t pc = ctx->pc;
            const uint32_t block = getRegU32(ctx, 29) - 128u;
            if (uint8_t *param = getMemPtr(rdram, block))
            {
                const uint32_t words[4] = {2u, 0u, 0u, 0u};
                std::memcpy(param, words, sizeof(words));
                SET_GPR_U32(ctx, 4, block);
                SET_GPR_U32(ctx, 5, block + 64u);
                g_hostCreateSocket(rdram, ctx, runtime);
                g_hostSocket = static_cast<int32_t>(getRegU32(ctx, 2));
            }
            ctx->r[4] = a0;
            ctx->r[5] = a1;
            ctx->r[2] = v0;
            ctx->pc = pc;
            std::cerr << "[pyrrhic:input] controller available from frame " << g_frame << ", socket " << g_hostSocket << std::endl;
        }

        // Before the switch: the game's own routine, untouched. After: the runtime's, on
        // the socket opened above instead of the handle the game holds.
        bool useHost(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            if (g_frame < g_padFromFrame)
            {
                return false;
            }
            if (!g_switched)
            {
                openHostSocket(rdram, ctx, runtime);
            }
            if (g_hostSocket < 0)
            {
                return false;
            }
            SET_GPR_U32(ctx, 4, static_cast<uint32_t>(g_hostSocket));
            return true;
        }

        template <int Routine>
        void polled(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            if (useHost(rdram, ctx, runtime))
            {
                g_hostRoutine[Routine](rdram, ctx, runtime);
            }
            else
            {
                g_original[Routine](rdram, ctx, runtime);
            }
        }

        void scriptedPadRead(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            if (!useHost(rdram, ctx, runtime))
            {
                g_original[kPadRead](rdram, ctx, runtime);
                return;
            }
            const uint32_t dataAddress = getRegU32(ctx, 5);
            g_hostRoutine[kPadRead](rdram, ctx, runtime);
            ++g_padReads;
            uint8_t *data = getMemPtr(rdram, dataAddress);
            if (data == nullptr || static_cast<int32_t>(getRegU32(ctx, 2)) <= 0)
            {
                return;
            }
            for (const ScriptedPress &press : g_script)
            {
                if (g_frame < press.firstFrame || g_frame > press.lastFrame)
                {
                    continue;
                }
                data[0] = static_cast<uint8_t>(data[0] & ~(press.mask & 0xFFu));
                data[1] = static_cast<uint8_t>(data[1] & ~(press.mask >> 8));
                if (press.stickX != 0)
                {
                    data[4] = static_cast<uint8_t>(128 + press.stickX);
                }
                if (press.stickY != 0)
                {
                    data[5] = static_cast<uint8_t>(128 + press.stickY);
                }
            }
        }

        // PYRRHIC_DRAW_EVERY=N: the game's copy of the SDK routine that starts a DMA transfer
        // (channel, tag address, ...) is skipped except around every N-th frame, so display
        // lists are not processed at all (0 = never draw). On PC nearly all host time goes
        // into that processing; guest logic does not depend on its result, only on the GS
        // "finished" event, which is flagged here instead. Frames saved with
        // PYRRHIC_SHOT_EVERY then miss whatever was uploaded during skipped frames.
        constexpr uint32_t kDmaSendAddress = 0x0027A210u;
        constexpr uint64_t kGsCsrFinish = 0x2u;
        PS2Runtime::RecompiledFunction g_originalDmaSend = nullptr;
        uint32_t g_drawEvery = 0;
        uint32_t g_drawFrom = 0xFFFFFFFFu; // PYRRHIC_DRAW_FROM=N: draw every frame from N on
        uint64_t g_skippedSends = 0;

        void maybeDmaSend(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            const uint32_t phase = g_drawEvery != 0u ? g_frame % g_drawEvery : 1u;
            if (g_frame >= g_drawFrom || (g_drawEvery != 0u && (phase == 0u || phase >= g_drawEvery - 2u)))
            {
                g_originalDmaSend(rdram, ctx, runtime);
                return;
            }
            ++g_skippedSends;
            runtime->memory().gs().csr.fetch_or(kGsCsrFinish);
            ctx->pc = getRegU32(ctx, 31);
        }

        // The frame the runtime last latched for its window, as a binary PPM.
        void saveFrame(PS2Runtime *runtime)
        {
            std::vector<uint8_t> pixels;
            uint32_t width = 0;
            uint32_t height = 0;
            if (!runtime->gs().copyLatchedHostPresentationFrame(pixels, width, height) || width == 0u || height == 0u ||
                pixels.size() < static_cast<size_t>(width) * height * 4u)
            {
                return;
            }
            char name[64];
            std::snprintf(name, sizeof(name), "shot-%06u.ppm", static_cast<unsigned>(g_frame));
            if (std::FILE *file = std::fopen(name, "wb"))
            {
                std::fprintf(file, "P6\n%u %u\n255\n", static_cast<unsigned>(width), static_cast<unsigned>(height));
                for (size_t i = 0; i < static_cast<size_t>(width) * height; ++i)
                {
                    std::fwrite(&pixels[i * 4u], 1, 3, file);
                }
                std::fclose(file);
            }
        }
    }

    void installScus97399Input(PS2Runtime &runtime)
    {
        // PYRRHIC_PAD=0 leaves the game's own controller code in place (no controller).
        const char *pad = std::getenv("PYRRHIC_PAD");
        if (pad == nullptr || pad[0] != '0')
        {
            if (const char *script = std::getenv("PYRRHIC_PAD_SCRIPT"))
            {
                parseScript(script);
            }
            // PYRRHIC_PAD_FROM=N: first frame at which the controller exists (default 90).
            if (const char *from = std::getenv("PYRRHIC_PAD_FROM"))
            {
                g_padFromFrame = static_cast<uint32_t>(std::strtoul(from, nullptr, 10));
            }

            // Fetch the runtime's routine for an address without leaving it installed.
            auto hostRoutineFor = [&runtime](const Binding &binding) -> PS2Runtime::RecompiledFunction
            {
                const PS2Runtime::RecompiledFunction original = runtime.lookupFunction(binding.address);
                if (!ps2_game_overrides::bindAddressHandler(runtime, binding.address, binding.handler))
                {
                    std::cerr << "[pyrrhic] no runtime routine for " << binding.handler << std::endl;
                    return nullptr;
                }
                const PS2Runtime::RecompiledFunction host = runtime.lookupFunction(binding.address);
                runtime.replaceFunction(binding.address, original);
                return host;
            };
            g_hostCreateSocket = hostRoutineFor(kCreateSocket);
            bool complete = g_hostCreateSocket != nullptr;
            for (int i = 0; i < kPadRoutineCount; ++i)
            {
                g_original[i] = runtime.lookupFunction(kPolled[i].address);
                g_hostRoutine[i] = hostRoutineFor(kPolled[i]);
                complete = complete && g_original[i] != nullptr && g_hostRoutine[i] != nullptr;
            }
            if (complete)
            {
                static constexpr PS2Runtime::RecompiledFunction kWrappers[kPadRoutineCount] = {
                    polled<kPadGetButtonProfile>, polled<kPadGetState>, scriptedPadRead,
                    polled<kVibGetProfile>, polled<kVibSetActParam>};
                for (int i = 0; i < kPadRoutineCount; ++i)
                {
                    runtime.replaceFunction(kPolled[i].address, kWrappers[i]);
                }
            }
        }
        if (const char *every = std::getenv("PYRRHIC_DRAW_EVERY"))
        {
            g_drawEvery = static_cast<uint32_t>(std::strtoul(every, nullptr, 10));
            if (const char *from = std::getenv("PYRRHIC_DRAW_FROM"))
            {
                g_drawFrom = static_cast<uint32_t>(std::strtoul(from, nullptr, 10));
            }
            g_originalDmaSend = runtime.lookupFunction(kDmaSendAddress);
            if (g_originalDmaSend != nullptr)
            {
                runtime.replaceFunction(kDmaSendAddress, maybeDmaSend);
            }
        }
        // PYRRHIC_SHOT_EVERY=N saves the presented frame every N frames as shot-<frame>.ppm
        // in the working directory (game-derived: stays in build/), from PYRRHIC_SHOT_FROM on.
        if (const char *every = std::getenv("PYRRHIC_SHOT_EVERY"))
        {
            g_shotEvery = static_cast<uint32_t>(std::strtoul(every, nullptr, 10));
        }
        if (const char *from = std::getenv("PYRRHIC_SHOT_FROM"))
        {
            g_shotFrom = static_cast<uint32_t>(std::strtoul(from, nullptr, 10));
        }
    }

    void inputFrameBoundary(PS2Runtime *runtime)
    {
        ++g_frame;
        if (g_shotEvery != 0u && g_frame >= g_shotFrom && g_frame % g_shotEvery == 0u)
        {
            saveFrame(runtime);
            std::cerr << "[pyrrhic:input] frame " << g_frame << ", pad reads " << g_padReads << std::endl;
        }
    }
}
