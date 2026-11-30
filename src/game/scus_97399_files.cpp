// SPDX-License-Identifier: GPL-3.0-only
//
// Native replacement for the game-specific IOP module of SCUS-97399.
//
// The game does not read its data through the SDK. Its sound client library has six small
// routines that submit a "module command" (a module tag, a command number and arguments)
// to the IOP sound driver, which forwards it to the game's own IOP module. That module
// owns the disc: it resolves names through the table of contents and reads the archives.
// The stock IOP layer never answers these commands, so the six submit routines are
// replaced here for the game's module tag; every other tag still goes to the original
// routine and on to the sound driver.
//
// What the game expects back (worked out from its EE-side callers and from the module's
// own command table, both read locally on the user's copy):
//  - blocking submits return the module's result word;
//  - asynchronous submits may carry a completion routine (result word, 64-bit argument)
//    that the sound client's pump routine calls on the calling thread at a later pump;
//  - the module mirrors its state into a status block in EE memory that the game reads
//    directly: sound-bank slots, for each file handle the size, a busy counter, the
//    position and the name, and the disc state.
//
// Files are served through PakArchive and the HAL, so the 3DS build can reuse this file
// unchanged apart from the runtime glue. Sound is not implemented (M5): banks report as
// loaded and empty.
#include "scus_97399_files.h"

#include "hal/file_system.h"
#include "pak_archive.h"
#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"
#include "runtime/ps2_memory.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>

namespace pyrrhic::game
{
    namespace
    {
        constexpr uint32_t kModuleTag = 0x534D5044u;

        // Submit routines of the sound client library. "Short" commands carry five
        // argument words; "data" commands carry a byte count and a pointer to a block.
        constexpr uint32_t kSubmitShortBlocking = 0x0026C940u;
        constexpr uint32_t kSubmitShortAsync = 0x0026C980u;
        constexpr uint32_t kSubmitShortAsyncNotify = 0x0026C9C8u;
        constexpr uint32_t kSubmitDataBlocking = 0x0026CA18u;
        constexpr uint32_t kSubmitDataAsync = 0x0026CA50u;
        constexpr uint32_t kSubmitDataAsyncNotify = 0x0026CA90u;
        // The sound client's pump: collects replies and runs completion routines.
        constexpr uint32_t kPump = 0x0026B918u;

        // Module commands (the module's table has 29 entries, 0x00-0x1C; the ones not
        // listed here are not sent by the EE code paths reached so far and return 0).
        enum Command : uint32_t
        {
            kCmdInit = 0x01,          // data: device mode, block A + size, status block + size,
                                      //       dual-layer flag, second-layer start
            kCmdLoadMemoryBank = 0x03, // short: owner, EE data, size -> slot or -1
            kCmdFreeMemoryBank = 0x04, // short: slot
            kCmdOpenDescriptor = 0x05, // data: like open
            kCmdRead = 0x06,          // short: handle, destination, length, wait flag -> length
            kCmdClose = 0x07,         // short: handle
            kCmdIsBuffered = 0x08,    // short: handle, byte count -> 1 when available
            kCmdPlaySound = 0x0A,     // data: sound parameters -> voice handle, 0 = none
            kCmdLoadDiscBank = 0x0D,  // data: name[16], pointer, kind -> bank id, 0 = none
            kCmdFreeDiscBank = 0x0E,  // short: bank id
            kCmdOpen = 0x0F,          // data: name[16], flags -> handle
            kCmdSetGroupMask = 0x10,  // short: set/clear, mask -> mask
            kCmdQuerySound = 0x13,    // short: bank id, sound index -> packed description
            kCmdEcho = 0x1A,          // short: token -> token (a marker the EE waits for)
            kCmdOpenStream = 0x1B,    // data: name[16], flags, extra -> handle
            kCmdSwapOption = 0x1C,    // short: value -> previous value
        };

        // Status block the module mirrors into EE memory (0x280 bytes).
        constexpr uint32_t kStatusSize = 0x280u;
        constexpr uint32_t kStatusCounter = 0x000u;      // bumped on every update
        constexpr uint32_t kStatusMemoryBanks = 0x004u;  // 5 x {state, owner}
        constexpr uint32_t kMemoryBankCount = 5u;
        constexpr uint32_t kMemoryBankLoaded = 4u;
        constexpr uint32_t kStatusDiscBanks = 0x02Cu;    // 8 x 0x20: handle, kind, -, name[16], flags
        constexpr uint32_t kDiscBankCount = 8u;
        constexpr uint32_t kDiscBankStride = 0x20u;
        constexpr uint32_t kDiscBankHandle = 0x00u;
        constexpr uint32_t kDiscBankName = 0x0Cu;
        constexpr uint32_t kDiscBankFlags = 0x1Cu;       // low 12 bits: generation; 0x3000: loaded
        constexpr uint32_t kDiscBankLoadedBits = 0x3000u;
        constexpr uint32_t kStatusFileBase = 0x12Cu;     // 6 x 0x30
        constexpr uint32_t kStatusFileStride = 0x30u;
        constexpr uint32_t kStatusFileSize = 0x00u;
        constexpr uint32_t kStatusFileBusy = 0x04u;      // bytes of the read in progress
        constexpr uint32_t kStatusFilePosition = 0x0Cu;
        constexpr uint32_t kStatusFileName = 0x20u;
        constexpr uint32_t kStatusFileNameSize = 0x10u;
        constexpr uint32_t kStatusDiscState = 0x278u;    // 2: being checked, 3: wrong disc (measured)
        // Measured on the PC runner: with 3 the game shows its wrong-disc screen, with 2 it
        // waits, with 0, 1, 4 or 5 it carries on to the main menu. 1 is used.
        constexpr uint32_t kDiscAccepted = 1u;
        constexpr uint32_t kStatusCounterCopy = 0x27Cu;

        struct Completion
        {
            uint32_t routine;
            uint64_t argument;
            uint32_t result;
        };

        struct State
        {
            std::unique_ptr<hal::FileSystem> fileSystem;
            PakArchive archive;
            uint32_t statusBlock = 0;
            uint32_t bankGeneration = 0;
            uint32_t groupMask = 0;
            uint32_t option = 0;
            std::string names[PakArchive::kMaxOpenFiles];
            Completion completions[32];
            int completionCount = 0;
            PS2Runtime::RecompiledFunction original[7] = {};
            bool trace = false;
            int traceBudget = 2000;
        };
        State g_state;

        uint32_t readGuestU32(uint8_t *rdram, uint32_t address)
        {
            uint32_t value = 0;
            if (const uint8_t *src = getConstMemPtr(rdram, address))
            {
                std::memcpy(&value, src, sizeof(value));
            }
            return value;
        }

        void writeGuestU32(uint8_t *rdram, uint32_t address, uint32_t value)
        {
            if (uint8_t *dst = getMemPtr(rdram, address))
            {
                std::memcpy(dst, &value, sizeof(value));
            }
        }

        struct Request
        {
            uint32_t command;
            uint32_t args[5];   // short commands
            uint32_t dataSize;  // data commands
            uint32_t data;
            bool isData;
        };

        // Every update of the status block bumps its counter, as the module does.
        void touchStatus(uint8_t *rdram)
        {
            const uint32_t block = g_state.statusBlock;
            if (block == 0u)
            {
                return;
            }
            const uint32_t counter = readGuestU32(rdram, block + kStatusCounter) + 1u;
            writeGuestU32(rdram, block + kStatusCounter, counter);
            writeGuestU32(rdram, block + kStatusCounterCopy, counter);
writeGuestU32(rdram, block + kStatusDiscState, kDiscAccepted);
        }

        void publishFile(uint8_t *rdram, int handle)
        {
            State &s = g_state;
            if (s.statusBlock == 0u || handle < 0 || handle >= PakArchive::kMaxOpenFiles)
            {
                return;
            }
            const uint32_t record = s.statusBlock + kStatusFileBase + static_cast<uint32_t>(handle) * kStatusFileStride;
            const bool open = s.archive.isOpen(handle);
            writeGuestU32(rdram, record + kStatusFileSize, s.archive.size(handle));
            writeGuestU32(rdram, record + kStatusFileBusy, 0u);
            writeGuestU32(rdram, record + kStatusFilePosition, s.archive.position(handle));
            if (uint8_t *dst = getMemPtr(rdram, record + kStatusFileName))
            {
                std::memset(dst, 0, kStatusFileNameSize);
                if (open)
                {
                    std::memcpy(dst, s.names[handle].data(),
                                s.names[handle].size() < kStatusFileNameSize - 1u ? s.names[handle].size() : kStatusFileNameSize - 1u);
                }
            }
            touchStatus(rdram);
        }

        // The EE passes names without an extension; the module appends one chosen by the
        // open flags and upper-cases the result.
        std::string fileNameFor(const char *name, uint32_t flags)
        {
            const char *extension = ".WAD";
            if ((flags & 0x20u) != 0u)
            {
                static const char *const kMovie[4] = {".PSS", ".M2V", ".PSW", ".M2W"};
                extension = kMovie[((flags & 0x40u) != 0u ? 1 : 0) + ((flags & 0x80u) != 0u ? 2 : 0)];
            }
            else if ((flags & 0xFu) == 1u)
            {
                extension = ".VAG";
            }
            else if ((flags & 0xFu) >= 2u)
            {
                extension = ".VPK";
            }
            std::string full = name;
            full += extension;
            for (char &c : full)
            {
                if (c >= 'a' && c <= 'z')
                {
                    c = static_cast<char>(c - 'a' + 'A');
                }
            }
            return full;
        }

        uint32_t openFile(uint8_t *rdram, uint32_t data)
        {
            State &s = g_state;
            char name[17] = {};
            if (const uint8_t *src = getConstMemPtr(rdram, data))
            {
                std::memcpy(name, src, 16);
            }
            const std::string fullName = fileNameFor(name, readGuestU32(rdram, data + 0x10u));

            // A name that is already open yields the same handle again.
            for (int i = 0; i < PakArchive::kMaxOpenFiles; ++i)
            {
                if (s.archive.isOpen(i) && s.names[i] == fullName)
                {
                    return static_cast<uint32_t>(i);
                }
            }
            const int handle = s.archive.open(fullName.c_str());
            if (s.trace || handle < 0)
            {
                std::cerr << "[pyrrhic:file] open " << fullName << " -> " << handle << " size "
                          << s.archive.size(handle) << " archive " << s.archive.archiveOf(handle) << std::endl;
            }
            if (handle >= 0)
            {
                s.names[handle] = fullName;
                publishFile(rdram, handle);
            }
            return static_cast<uint32_t>(handle);
        }

        uint32_t discBankRecord(uint32_t slot)
        {
            return g_state.statusBlock + kStatusDiscBanks + slot * kDiscBankStride;
        }

        uint32_t execute(uint8_t *rdram, const Request &request)
        {
            State &s = g_state;
            switch (request.command)
            {
            case kCmdInit:
            {
                // Words 5 and 6 (dual-layer flag, second-layer start) tell the module where
                // to look for the second archive on the disc. Files are served by name
                // here, so they are not needed.
                s.statusBlock = readGuestU32(rdram, request.data + 0x0Cu);
                if (readGuestU32(rdram, request.data + 0x10u) != kStatusSize)
                {
                    std::cerr << "[pyrrhic:file] unexpected status block size" << std::endl;
                    s.statusBlock = 0u;
                    return 0xFFFFFFFFu;
                }
                if (uint8_t *block = getMemPtr(rdram, s.statusBlock))
                {
                    std::memset(block, 0, kStatusSize);
                }
                if (!s.archive.mounted())
                {
                    const std::string root = PS2Runtime::getIoPaths().cdRoot.string();
                    s.fileSystem = hal::createDiscFileSystem(root.c_str());
                    // PYRRHIC_PREFER_ARCHIVE=0|1: take repeated names from that archive
                    // (diagnostic; used to exercise the second-layer archive).
                    const char *prefer = std::getenv("PYRRHIC_PREFER_ARCHIVE");
                    if (!s.archive.mount(*s.fileSystem, prefer != nullptr ? std::atoi(prefer) : -1))
                    {
                        std::cerr << "[pyrrhic:file] cannot read the table of contents in " << root << std::endl;
                        return 0xFFFFFFFEu;
                    }
                    std::cerr << "[pyrrhic:file] mounted, " << s.archive.entryCount() << " names, dual-layer words "
                              << readGuestU32(rdram, request.data + 0x14u) << " "
                              << readGuestU32(rdram, request.data + 0x18u) << std::endl;
                }
                touchStatus(rdram);
                return 0u;
            }
            case kCmdOpen:
            case kCmdOpenDescriptor:
            case kCmdOpenStream:
                return openFile(rdram, request.data);
            case kCmdRead:
            {
                const int handle = static_cast<int>(request.args[0]);
                const uint32_t left = s.archive.size(handle) - s.archive.position(handle);
                const uint32_t length = request.args[2] < left ? request.args[2] : left;
                uint8_t *dst = getMemPtr(rdram, request.args[1]);
                const uint32_t got = (dst != nullptr && length != 0u) ? s.archive.read(handle, dst, length) : 0u;
                if (got != length)
                {
                    std::cerr << "[pyrrhic:file] short read on handle " << handle << ": " << got << " of "
                              << length << std::endl;
                }
                publishFile(rdram, handle);
                return length;
            }
            case kCmdClose:
            {
                const int handle = static_cast<int>(request.args[0]);
                s.archive.close(handle);
                publishFile(rdram, handle);
                return 0u;
            }
            case kCmdIsBuffered:
                return 1u;
            case kCmdEcho:
                return request.args[0];
            case kCmdSwapOption:
            {
                const uint32_t previous = s.option;
                s.option = request.args[0];
                return previous;
            }
            case kCmdSetGroupMask:
                s.groupMask = request.args[0] != 0u ? (s.groupMask | request.args[1]) : (s.groupMask & ~request.args[1]);
                return s.groupMask;

            // Sound. There is no audio yet (M5): banks "load" at once and contain no
            // sounds, so the game's sound objects settle in their "nothing to play" state
            // instead of waiting for a bank for ever.
            case kCmdLoadMemoryBank:
            {
                if (s.statusBlock == 0u || request.args[2] > 0x19000u)
                {
                    return 0xFFFFFFFFu;
                }
                for (uint32_t slot = 0; slot < kMemoryBankCount; ++slot)
                {
                    const uint32_t record = s.statusBlock + kStatusMemoryBanks + slot * 8u;
                    if (readGuestU32(rdram, record) == 0u)
                    {
                        writeGuestU32(rdram, record, kMemoryBankLoaded);
                        writeGuestU32(rdram, record + 4u, request.args[0]);
                        touchStatus(rdram);
                        return slot;
                    }
                }
                return 0xFFFFFFFFu;
            }
            case kCmdFreeMemoryBank:
                if (s.statusBlock != 0u && request.args[0] < kMemoryBankCount)
                {
                    const uint32_t record = s.statusBlock + kStatusMemoryBanks + request.args[0] * 8u;
                    writeGuestU32(rdram, record, 0u);
                    writeGuestU32(rdram, record + 4u, 0u);
                    touchStatus(rdram);
                }
                return 0u;
            case kCmdLoadDiscBank:
            {
                if (s.statusBlock == 0u)
                {
                    return 0u;
                }
                for (uint32_t slot = 0; slot < kDiscBankCount; ++slot)
                {
                    const uint32_t record = discBankRecord(slot);
                    if (readGuestU32(rdram, record + kDiscBankHandle) != 0u)
                    {
                        continue;
                    }
                    s.bankGeneration = (s.bankGeneration + 1u) & 0xFFFu;
                    if (s.bankGeneration == 0u)
                    {
                        s.bankGeneration = 1u;
                    }
                    writeGuestU32(rdram, record + kDiscBankHandle, 1u);
                    writeGuestU32(rdram, record + kDiscBankFlags, s.bankGeneration | kDiscBankLoadedBits);
                    uint8_t *dst = getMemPtr(rdram, record + kDiscBankName);
                    const uint8_t *src = getConstMemPtr(rdram, request.data);
                    if (dst != nullptr && src != nullptr)
                    {
                        std::memcpy(dst, src, 15);
                        dst[15] = 0u;
                    }
                    touchStatus(rdram);
                    return slot + s.bankGeneration * 16u;
                }
                return 0u;
            }
            case kCmdFreeDiscBank:
                if (s.statusBlock != 0u)
                {
                    const uint32_t record = discBankRecord(request.args[0] & 0xFu);
                    writeGuestU32(rdram, record + kDiscBankHandle, 0u);
                    writeGuestU32(rdram, record + kDiscBankName, 0u);
                    writeGuestU32(rdram, record + kDiscBankFlags, readGuestU32(rdram, record + kDiscBankFlags) & 0xFFFFC000u);
                    touchStatus(rdram);
                }
                return 0u;
            case kCmdQuerySound:
                // Packed reply: voice count (4 bits), "exists" bit, sound index (11 bits),
                // bank id (16 bits). No voices, does not exist.
                return ((request.args[1] & 0x7FFu) << 16) | (request.args[0] & 0xFFFFu);
            case kCmdPlaySound:
                return 0u;
            default:
                return 0u;
            }
        }

        void traceRequest(const Request &request, const char *kind, uint32_t result)
        {
            State &s = g_state;
            if (!s.trace || s.traceBudget <= 0)
            {
                return;
            }
            --s.traceBudget;
            std::cerr << "[pyrrhic:smpd] " << kind << " cmd=0x" << std::hex << request.command;
            if (request.isData)
            {
                std::cerr << " size=0x" << request.dataSize << " data=0x" << request.data;
            }
            else
            {
                for (uint32_t arg : request.args)
                {
                    std::cerr << " 0x" << arg;
                }
            }
            std::cerr << " -> 0x" << result << std::dec << std::endl;
        }

        enum SubmitKind
        {
            kShortBlocking,
            kShortAsync,
            kShortAsyncNotify,
            kDataBlocking,
            kDataAsync,
            kDataAsyncNotify,
            kPumpSlot,
        };

        template <int Kind>
        void submit(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            State &s = g_state;
            if (getRegU32(ctx, 4) != kModuleTag)
            {
                // Another module's command: the sound driver handles those. Tail call.
                s.original[Kind](rdram, ctx, runtime);
                return;
            }

            Request request = {};
            request.command = getRegU32(ctx, 5);
            request.isData = Kind >= kDataBlocking;
            uint32_t routine = 0;
            uint64_t argument = 0;
            if (request.isData)
            {
                request.dataSize = getRegU32(ctx, 6);
                request.data = getRegU32(ctx, 7);
                if (Kind == kDataAsyncNotify)
                {
                    routine = getRegU32(ctx, 8);
                    argument = GPR_U64(ctx, 9);
                }
            }
            else
            {
                for (int i = 0; i < 5; ++i)
                {
                    request.args[i] = getRegU32(ctx, 6 + i);
                }
                if (Kind == kShortAsyncNotify)
                {
                    // Sixth..: completion routine in the next register, its 64-bit argument
                    // in the caller's first stack slot.
                    routine = getRegU32(ctx, 11);
                    if (const uint8_t *slot = getConstMemPtr(rdram, getRegU32(ctx, 29)))
                    {
                        std::memcpy(&argument, slot, sizeof(argument));
                    }
                }
            }

            const uint32_t result = execute(rdram, request);
            static const char *const kNames[] = {"short", "short-async", "short-notify", "data", "data-async", "data-notify"};
            traceRequest(request, kNames[Kind], result);

            if (routine != 0u)
            {
                if (s.completionCount < static_cast<int>(sizeof(s.completions) / sizeof(s.completions[0])))
                {
                    s.completions[s.completionCount++] = Completion{routine, argument, result};
                }
                else
                {
                    std::cerr << "[pyrrhic:smpd] completion queue full, dropping one" << std::endl;
                }
            }
            setReturnU32(ctx, result);
            ctx->pc = getRegU32(ctx, 31);
        }

        // Pump: run the completion routines queued by earlier submits, then the original.
        // A guest routine can stop at a scheduler checkpoint and be resumed later by the
        // runtime, in which case it has not returned yet when the host call comes back;
        // then leave at once (the rest of the queue waits for the next pump).
        void pump(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
        {
            State &s = g_state;
            const uint32_t returnAddress = getRegU32(ctx, 31);
            while (s.completionCount > 0)
            {
                const Completion completion = s.completions[0];
                --s.completionCount;
                std::memmove(&s.completions[0], &s.completions[1], sizeof(Completion) * static_cast<size_t>(s.completionCount));

                PS2Runtime::RecompiledFunction routine = runtime->lookupFunction(completion.routine);
                if (routine == nullptr)
                {
                    std::cerr << "[pyrrhic:smpd] no function at completion routine 0x" << std::hex
                              << completion.routine << std::dec << std::endl;
                    continue;
                }
                SET_GPR_S32(ctx, 4, static_cast<int32_t>(completion.result));
                SET_GPR_U64(ctx, 5, completion.argument);
                SET_GPR_U32(ctx, 31, returnAddress);
                ctx->pc = completion.routine;
                routine(rdram, ctx, runtime);
                if (ctx->pc != returnAddress)
                {
                    // Not finished inside this host call (it continues in another
                    // generated function, or stopped at a checkpoint). The runtime
                    // carries on from ctx->pc and returns to our caller.
                    return;
                }
            }
            SET_GPR_U32(ctx, 31, returnAddress);
            ctx->pc = kPump;
            s.original[kPumpSlot](rdram, ctx, runtime);
        }
    }

    void installScus97399FileService(PS2Runtime &runtime)
    {
        State &s = g_state;
        s.trace = std::getenv("PYRRHIC_TRACE_FILES") != nullptr;

        static constexpr uint32_t kAddresses[7] = {
            kSubmitShortBlocking, kSubmitShortAsync, kSubmitShortAsyncNotify,
            kSubmitDataBlocking, kSubmitDataAsync, kSubmitDataAsyncNotify, kPump};
        static constexpr PS2Runtime::RecompiledFunction kReplacements[7] = {
            submit<kShortBlocking>, submit<kShortAsync>, submit<kShortAsyncNotify>,
            submit<kDataBlocking>, submit<kDataAsync>, submit<kDataAsyncNotify>, pump};
        for (int i = 0; i < 7; ++i)
        {
            s.original[i] = runtime.lookupFunction(kAddresses[i]);
            if (s.original[i] == nullptr)
            {
                std::cerr << "[pyrrhic:file] no function at 0x" << std::hex << kAddresses[i] << std::dec
                          << ", file service not installed" << std::endl;
                return;
            }
        }
        for (int i = 0; i < 7; ++i)
        {
            runtime.replaceFunction(kAddresses[i], kReplacements[i]);
        }
    }
}
