// SPDX-License-Identifier: GPL-3.0-only
//
// Game overrides for SCUS-97399 (NTSC-U). The boot ELF is stripped, so the Ghidra export only
// binds the kernel syscall wrappers. The statically linked Sony SDK routines below talk to
// the IOP through the raw SIF command protocol, which the runtime does not emulate; each one
// is rebound to the runtime's own implementation of the same SDK call.
//
// Addresses were identified by PS2Recomp's analyzer (SDK signature scan) on the user's own
// ELF and are only valid for the build matched by the descriptor at the bottom.
//
// Known gap (docs/M1-NOTES.md): the game's file requests travel through its sound driver's
// RPC service to a game-specific IOP module, and the stock IOP layer does not answer them,
// so boot stops at the first file load. Nothing here works around that yet.
#include "game_overrides.h"
#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"
#include "runtime/ps2_memory.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

namespace
{
    struct Binding
    {
        uint32_t address;
        const char *handler;
    };

    constexpr Binding kSdkBindings[] = {
        // SIF command layer: sets up the EE<->IOP command channel and its handler table.
        {0x00296518u, "sceSifInitCmd"},
        {0x00296798u, "sceSifExitCmd"},
        {0x002967D0u, "sceSifAddCmdHandler"},
        {0x00296848u, "sceSifRemoveCmdHandler"},
        {0x002969D0u, "sceSifSendCmd"},
        // SIF RPC layer: initialises RPC, binds a client to an IOP service, calls it and
        // polls for completion. Everything the game asks of the IOP goes through these.
        {0x00296C48u, "sceSifInitRpc"},
        {0x00297290u, "sceSifBindRpc"},
        {0x00297470u, "sceSifCallRpc"},
        {0x00297670u, "sceSifCheckStatRpc"},
        // IOP heap and module loading.
        {0x00298770u, "sceSifInitIopHeap"},
        {0x002987F8u, "sceSifAllocIopHeap"},
        {0x00298AA0u, "sceSifLoadFileReset"},
        {0x00298AD8u, "_sceSifLoadModuleBuffer"},
        {0x00298D08u, "_sceSifLoadModule"},
        // IOP reset / reboot handshake.
        {0x00298F78u, "sceSifResetIop"},
        {0x002990D0u, "sceSifSyncIop"},
        {0x00299120u, "sceSifRebootIop"},
        // Disc drive control. The SDK versions issue drive commands over SIF RPC to an IOP
        // service that the runtime does not provide.
        {0x0027A5A8u, "sceCdSync"},
        {0x0027A648u, "sceCdSyncS"},
        {0x0027A810u, "sceCdInit"},
        {0x0027ABD0u, "sceCdMmode"},
        // File I/O (the SDK's fileio RPC client): served from the host directory instead.
        {0x00297DC0u, "sceFsInit"},
        {0x00298058u, "sceFsReset"},
        {0x00298090u, "sceOpen"},
        {0x00298320u, "sceClose"},
        {0x002984A0u, "sceRead"},
    };

    // SDK routine that asks the drive whether the disc is dual layer and where the second
    // layer starts: (int *isDual, uint32_t *layer1Start) -> nonzero on success. The runtime
    // has no handler for it. ASSUMPTION: reporting a single-layer disc is acceptable because
    // the runner serves both layers' files by name from one directory.
    constexpr uint32_t kReadDvdDualInfoAddress = 0x0027AB00u;

    void readDvdDualInfo(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)runtime;
        const uint32_t zero = 0u;
        for (int reg = 4; reg <= 5; ++reg)
        {
            const uint32_t address = getRegU32(ctx, reg);
            if (uint8_t *dst = address != 0u ? getMemPtr(rdram, address) : nullptr)
            {
                std::memcpy(dst, &zero, sizeof(zero));
            }
        }
        std::cerr << "[pyrrhic] sceCdReadDvdDualInfo -> single layer" << std::endl;
        setReturnS32(ctx, 1);
    }

    // Boot diagnostics, only installed when PYRRHIC_TRACE_RPC is set: print the first SIF RPC
    // binds and calls (service id, function number, payload sizes) before handing them to
    // the runtime. This is how the list of IOP services in docs/M1-NOTES.md was obtained.
    constexpr uint32_t kSifBindRpcAddress = 0x00297290u;
    constexpr uint32_t kSifCallRpcAddress = 0x00297470u;
    PS2Runtime::RecompiledFunction g_runtimeSifBindRpc = nullptr;
    PS2Runtime::RecompiledFunction g_runtimeSifCallRpc = nullptr;
    int g_rpcTraceBudget = 400;

    void tracedSifBindRpc(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (g_rpcTraceBudget > 0)
        {
            --g_rpcTraceBudget;
            std::cerr << "[pyrrhic:rpc] bind client=0x" << std::hex << getRegU32(ctx, 4)
                      << " sid=0x" << getRegU32(ctx, 5) << std::dec << std::endl;
        }
        g_runtimeSifBindRpc(rdram, ctx, runtime);
    }

    void tracedSifCallRpc(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (g_rpcTraceBudget > 0)
        {
            --g_rpcTraceBudget;
            std::cerr << "[pyrrhic:rpc] call client=0x" << std::hex << getRegU32(ctx, 4)
                      << " fn=0x" << getRegU32(ctx, 5) << " mode=0x" << getRegU32(ctx, 6)
                      << std::dec << " send=" << getRegU32(ctx, 8) << " recv=" << getRegU32(ctx, 10)
                      << std::endl;
        }
        g_runtimeSifCallRpc(rdram, ctx, runtime);
    }

    // SDK debug-console write: (const char *text, int length) -> bytes written. The SDK
    // version blocks on a debug-host channel that does not exist here and the runtime's
    // handler for it is a hard error, so print the text on the host instead.
    // ASSUMPTION: argument order inferred from the values seen at the first call.
    // A line that repeats is printed once and then counted, because the game retries some
    // failed operations in a tight loop.
    constexpr uint32_t kTtyWriteAddress = 0x00294ED8u;
    std::string g_lastTtyLine;
    uint64_t g_ttyRepeats = 0u;

    void ttyWrite(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)runtime;
        const uint32_t address = getRegU32(ctx, 4);
        const uint32_t length = getRegU32(ctx, 5);
        const uint8_t *text = (address != 0u && length <= 4096u) ? getMemPtr(rdram, address) : nullptr;
        if (text != nullptr && length != 0u)
        {
            const std::string line(reinterpret_cast<const char *>(text), length);
            if (line == g_lastTtyLine)
            {
                // Report progress at 1, 10, 100, ... repeats.
                ++g_ttyRepeats;
                uint64_t power = 1u;
                while (power * 10u <= g_ttyRepeats)
                {
                    power *= 10u;
                }
                if (g_ttyRepeats == power)
                {
                    std::cout << "[tty] (previous line repeated " << g_ttyRepeats << " times)" << std::endl;
                }
            }
            else
            {
                g_lastTtyLine = line;
                g_ttyRepeats = 0u;
                std::cout << "[tty] " << line;
                if (line.back() != '\n')
                {
                    std::cout << '\n';
                }
                std::cout.flush();
            }
        }
        setReturnS32(ctx, static_cast<int32_t>(length));
    }

    // Game routine that receives main's (argc, argv) and picks where files come from: the
    // disc when argv[0] names the disc drive, a development host otherwise (which expects a
    // different directory layout). The runtime starts the game without arguments, so call
    // the original with the argv[0] a retail boot would pass.
    constexpr uint32_t kSelectFileDeviceAddress = 0x0017AA88u;
    constexpr char kBootPath[] = "cdrom0:\\SCUS_973.99;1";
    PS2Runtime::RecompiledFunction g_originalSelectFileDevice = nullptr;

    void selectFileDeviceWithDiscArgs(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        // Borrow 64 bytes of guest stack for argv[0]'s pointer and text; the callee's own
        // frames grow below the lowered stack pointer and cannot overwrite them.
        constexpr uint32_t kScratch = 64u;
        const uint32_t savedSp = getRegU32(ctx, 29);
        const uint32_t scratch = savedSp - kScratch;
        uint8_t *host = getMemPtr(rdram, scratch);
        if (g_originalSelectFileDevice == nullptr || host == nullptr)
        {
            setReturnS32(ctx, 1);
            return;
        }

        const uint32_t textAddress = scratch + 8u;
        std::memcpy(host, &textAddress, sizeof(textAddress));
        std::memcpy(host + 8, kBootPath, sizeof(kBootPath));

        SET_GPR_U32(ctx, 29, scratch);
        SET_GPR_U32(ctx, 4, 1u);
        SET_GPR_U32(ctx, 5, scratch);
        g_originalSelectFileDevice(rdram, ctx, runtime);
        SET_GPR_U32(ctx, 29, savedSp);
    }

    void applyScus97399(PS2Runtime &runtime)
    {
        for (const Binding &binding : kSdkBindings)
        {
            if (!ps2_game_overrides::bindAddressHandler(runtime, binding.address, binding.handler))
            {
                std::cerr << "[pyrrhic] could not bind " << binding.handler << std::endl;
            }
        }
        runtime.replaceFunction(kReadDvdDualInfoAddress, readDvdDualInfo);

        runtime.replaceFunction(kTtyWriteAddress, ttyWrite);

        if (std::getenv("PYRRHIC_TRACE_RPC") != nullptr)
        {
            g_runtimeSifBindRpc = runtime.lookupFunction(kSifBindRpcAddress);
            g_runtimeSifCallRpc = runtime.lookupFunction(kSifCallRpcAddress);
            if (g_runtimeSifBindRpc != nullptr && g_runtimeSifCallRpc != nullptr)
            {
                runtime.replaceFunction(kSifBindRpcAddress, tracedSifBindRpc);
                runtime.replaceFunction(kSifCallRpcAddress, tracedSifCallRpc);
            }
        }

        g_originalSelectFileDevice = runtime.lookupFunction(kSelectFileDeviceAddress);
        runtime.replaceFunction(kSelectFileDeviceAddress, selectFileDeviceWithDiscArgs);
    }
}

PS2_REGISTER_GAME_OVERRIDE("Pyrrhic SCUS-97399 SDK bindings", "SCUS_973.99", 0x00100008u, 0x822956F8u, applyScus97399)
