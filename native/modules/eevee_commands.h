// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/mods/dsmod_module_extensions.h"

#include <cstdint>

namespace eevee {

enum class CommandKind : uint32_t { BattleMenu = 0x100, BattleMove = 0x200, SwapParty = 0x300, SwapMoves = 0x400, BattleDirectMove = 0x500, BattleSwitch = 0x600, UseItem = 0x700, BattleItem = 0x800, CatchMenu = 0x900, CatchItem = 0xa00, OpenFieldBag = 0xb00, BattleTarget = 0xc00, ForcedSwitch = 0xd00 };
enum class CommandResult { Waiting, Accepted, Expired };

// Keep the guest protocol paired with eevee_battle_guest.S. A request carries
// the consumer's tick in the high word, the command kind and its argument below.
class CommandChannel {
public:
    bool Pending() const { return pending != 0; }
    bool Pending(CommandKind kind) const {
        return (static_cast<uint32_t>(pending) & 0xffffff00u) == static_cast<uint32_t>(kind);
    }

    bool Submit(const EdenDsmodHostExtensions& mailbox, CommandKind kind,
                uint32_t tick, uint8_t argument) {
        if (Pending() || !mailbox.store_u64 || !mailbox.load_u64)
            return false;
        const auto request = (uint64_t{tick} << 32) | static_cast<uint32_t>(kind) | argument;
        if (!mailbox.store_u64(mailbox.userdata, Request, request))
            return false;
        pending = request;
        return true;
    }

    CommandResult Poll(const EdenDsmodHostExtensions& mailbox, CommandKind kind,
                       uint32_t tick, bool fresh, uint8_t& argument) {
        if (!Pending(kind))
            return CommandResult::Waiting;
        uint64_t accepted{};
        if (mailbox.load_u64(mailbox.userdata, Result, &accepted) && accepted == pending) {
            argument = static_cast<uint8_t>(pending);
            pending = 0;
            return CommandResult::Accepted;
        }
        if (fresh && tick - static_cast<uint32_t>(pending >> 32) <= 4)
            return CommandResult::Waiting;
        if (!mailbox.store_u64(mailbox.userdata, Request, 0))
            return CommandResult::Waiting;
        pending = 0;
        return CommandResult::Expired;
    }

private:
    static constexpr uint32_t Request = 8, Result = 16;
    uint64_t pending{};
};

} // namespace eevee
