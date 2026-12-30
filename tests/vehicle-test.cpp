#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "../src/vehicle_automation.hpp"

#include <algorithm>
#include <cstdlib>
#include <string_view>
#include <vector>

namespace {
namespace auto_veh = vehicle_automation;
namespace native = vise::natives;
using auto_veh::Handle;

void Require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

struct Mutation {
    std::uint64_t native;
    std::uint32_t argument;
    bool operator==(const Mutation&) const = default;
};

struct Game {
    Handle player{11, 91};
    Handle driver = player;
    Handle vehicle{45, 205};
    std::uint32_t access{};
    std::uint32_t tracker{};
    bool exists = true;
    bool needsKey{};
    bool neverUnlocks{};
    bool blockFirstRemoval{};
    bool failedTrackerRead{};
    unsigned removedLogs{};
    unsigned keyLogs{};
    std::vector<Mutation> changes;
};

void VISE_CALL Log(void* context, vise_log_level_t, vise_str_view_t line) {
    auto& game = *static_cast<Game*>(context);
    const std::string_view text(line.data, line.len);
    if (text.find("removed tracker") != std::string_view::npos) {
        ++game.removedLogs;
    }
    if (text.find("immobilizer cleared") != std::string_view::npos) {
        ++game.keyLogs;
    }
}

vise_status_t VISE_CALL Invoke(void* context, std::uint64_t hash, vise_native_ctx_v1* call) {
    auto& game = *static_cast<Game*>(context);
    Require(call->size == sizeof(*call), "native frame size");
    call->return_count = VISE_NATIVE_MAX_RETURNS;
    const auto entity = [&](Handle handle) {
        call->returns[0] = handle.first;
        call->returns[1] = handle.second;
    };

    if (hash == native::PLAYER::PLAYER_PED_ID) {
        Require(call->arg_count == 0, "player getter ABI");
        entity(game.player);
        return VISE_OK;
    }
    if (hash == native::PED::GET_VEHICLE_PED_IS_USING) {
        Require(call->arg_count == 3 && call->args[0] == game.player.first &&
                call->args[1] == game.player.second && call->args[2] == 0, "current vehicle getter ABI");
        entity(game.vehicle);
        return VISE_OK;
    }
    Require(call->args[0] == game.vehicle.first && call->args[1] == game.vehicle.second,
            "every vehicle operation uses the current full handle");
    switch (hash) {
    case native::VEHICLE::GET_PED_IN_VEHICLE_SEAT:
        Require(call->arg_count == 3 && call->args[2] == UINT32_MAX, "query the driver seat");
        entity(game.driver);
        break;
    case native::ENTITY::DOES_ENTITY_EXIST:
        Require(call->arg_count == 2, "vehicle existence ABI");
        call->returns[0] = game.exists;
        break;
    case native::VEHICLE::_GET_CURRENT_MOD_ITEM_IN_SLOT_ON_VEHICLE:
        Require(call->arg_count == 3, "vehicle slot reader ABI");
        if (call->args[2] == 0x8C570222) {
            if (game.failedTrackerRead) {
                return VISE_ERR_UNAVAILABLE;
            }
            // VISE's slot getter sign-extends 32-bit hashes into the return.
            call->returns[0] = static_cast<std::uint64_t>(static_cast<std::int32_t>(game.tracker));
        } else {
            Require(call->args[2] == 0x2FBB0D9A, "key access slot ABI");
            call->returns[0] = static_cast<std::uint64_t>(static_cast<std::int32_t>(game.access));
        }
        break;
    case native::VEHICLE::_VEHICLE_IS_KEY_LOCKED:
        Require(call->arg_count == 2, "key lock getter ABI");
        call->returns[0] = game.needsKey || game.neverUnlocks;
        break;
    case native::VEHICLE::_REMOVE_MOD_ITEM_FROM_VEHICLE:
        Require(call->arg_count == 3, "remove mod item ABI");
        game.changes.push_back({hash, static_cast<std::uint32_t>(call->args[2])});
        if (game.blockFirstRemoval) {
            game.blockFirstRemoval = false;
        } else if (call->args[2] == game.tracker || call->args[2] == 0x8C570222) {
            game.tracker = 0;
        }
        break;
    case native::VEHICLE::SET_VEHICLE_DOORS_LOCKED:
        Require(call->arg_count == 3 && call->args[2] == 1, "door unlock ABI");
        game.changes.push_back({hash, 1});
        break;
    case native::VEHICLE::_SET_VEHICLE_NEEDS_KEYS:
        Require(call->arg_count == 3 && call->args[2] == 0, "key flag ABI");
        game.changes.push_back({hash, 0});
        game.needsKey = false;
        break;
    case native::VEHICLE::_SET_VEHICLE_NEVER_UNLOCKS:
        Require(call->arg_count == 3 && call->args[2] == 0, "second key flag ABI");
        game.changes.push_back({hash, 0});
        game.neverUnlocks = false;
        break;
    default:
        Require(false, "unexpected native call");
    }
    return VISE_OK;
}

struct Fixture {
    Game game;
    vise_host_api_v1 host{};
    auto_veh::Automation mod;
    explicit Fixture(auto_veh::Options options) {
        host.ctx = &game;
        host.invoke_native = Invoke;
        host.log = Log;
        mod.options = options;
    }
    void Tick(ULONGLONG now) {
        if (mod.Due(now)) {
            mod.Tick(host, now);
        }
    }
};

constexpr auto Remove = native::VEHICLE::_REMOVE_MOD_ITEM_FROM_VEHICLE;
constexpr auto Lock = native::VEHICLE::SET_VEHICLE_DOORS_LOCKED;
constexpr auto NeedsKeys = native::VEHICLE::_SET_VEHICLE_NEEDS_KEYS;
constexpr auto NeverUnlocks = native::VEHICLE::_SET_VEHICLE_NEVER_UNLOCKS;
}  // namespace

int main() {
    for (const std::uint32_t item : {
            0x8BC8BE8Du, 0x3A402C7Eu, 0xBCD8A25Fu, 0x499DEBECu,
            0x6CFDDD3Eu, 0x2147F71Cu, 0xABCDEF01u}) {
        Fixture f({true, false});
        f.game.tracker = item;
        f.game.access = 0xEAA8AF33;
        f.game.needsKey = true;
        f.Tick(0);
        f.Tick(300);
        Require(f.game.changes == std::vector<Mutation>{{Remove, item}},
                "remove each known and new tracker by its installed item hash");
        Require(f.game.removedLogs == 1 && f.game.needsKey, "tracker readback and separate keyless switch");
    }

    Fixture keyless({false, true});
    keyless.game.access = 0xEAA8AF33;
    keyless.game.needsKey = true;
    keyless.game.neverUnlocks = true;
    keyless.game.tracker = 0x3A402C7E;
    keyless.Tick(0);
    keyless.Tick(300);
    Require(keyless.game.changes == std::vector<Mutation>{{Lock, 1}, {NeedsKeys, 0}, {NeverUnlocks, 0}},
            "Kerosene keyless sequence runs once on a locked keyless car");
    Require(keyless.game.keyLogs == 1 && keyless.game.tracker == 0x3A402C7E, "key readback and separate tracker switch");

    Fixture ordinary({true, true});
    ordinary.game.access = 0x87654321;
    ordinary.game.needsKey = true;
    ordinary.Tick(0);
    Require(ordinary.game.changes.empty(), "ordinary unlocked tracker slot and conventional ignition untouched");
    ordinary.game.access = 0xEAA8AF33;
    ordinary.game.needsKey = false;
    ordinary.Tick(300);
    Require(ordinary.game.changes.empty(), "already authorized keyless ignition untouched");
    ordinary.game.failedTrackerRead = true;
    ordinary.game.tracker = 0x6CFDDD3E;
    ordinary.Tick(600);
    Require(ordinary.game.changes.empty(), "no write on failed tracker read");

    Fixture passenger({true, true});
    passenger.game.driver.second += 1;
    passenger.game.tracker = 0xBCD8A25F;
    passenger.game.access = 0xEAA8AF33;
    passenger.game.neverUnlocks = true;
    passenger.Tick(0);
    Require(passenger.game.changes.empty(), "a different full driver handle leaves the car untouched");
    passenger.game.driver = passenger.game.player;
    passenger.Tick(100);
    Require(passenger.game.changes == std::vector<Mutation>{{Remove, 0xBCD8A25F}, {Lock, 1}, {NeedsKeys, 0}, {NeverUnlocks, 0}},
            "same vehicle activates each option when the player takes the driver seat");

    Fixture late({true, true});
    late.Tick(0);
    late.game.tracker = 0x499DEBEC;
    late.game.blockFirstRemoval = true;
    late.Tick(1500);
    Require(late.game.tracker == 0x499DEBEC && late.game.changes.size() == 1, "late tracker first removal queued");
    late.Tick(2500);
    late.Tick(4000);
    Require(late.game.tracker == 0 && late.game.removedLogs == 1, "bounded fallback and late tracker verification");
    Require(std::find(late.game.changes.begin(), late.game.changes.end(), Mutation{Remove, 0x8C570222}) != late.game.changes.end(),
            "tracker fallback includes the tracker slot");
    late.game.vehicle = {111, 222};
    late.game.tracker = 0x6CFDDD3E;
    late.Tick(4100);
    Require(late.game.changes.back() == Mutation{Remove, 0x6CFDDD3E}, "vehicle switch starts a fresh check");
    late.game.vehicle = {};
    late.Tick(4200);
    late.game.vehicle = {111, 222};
    late.game.tracker = 0x6CFDDD3E;
    late.Tick(4300);
    Require(late.game.tracker == 0, "exit and re-entry checks the same vehicle again");

    Fixture disabled({false, false});
    disabled.game.tracker = 0x3A402C7E;
    disabled.game.needsKey = true;
    Require(!disabled.mod.Due(0), "both switches off skip all vehicle polling");
    std::puts("PASS: vehicle native ABI, all tracker variants, keyless guard, driver entry, late retry and independent switches.");
}
