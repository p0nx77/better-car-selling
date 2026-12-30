#pragma once

#include <Windows.h>
#include <vise.h>
#include <vise_natives.hpp>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <optional>

namespace vehicle_automation {
namespace native = vise::natives;

struct Options {
    bool autoRemoveTracker{};
    bool autoNoKeyNeeded{};
};

struct Handle {
    std::uint64_t first{};
    std::uint64_t second{};
    [[nodiscard]] bool valid() const noexcept { return first != 0; }
    bool operator==(const Handle&) const = default;
};

// These are the slots read by the game's WAiNK access and tracker panels.
inline constexpr std::uint32_t kTrackerSlot = 0x8C570222;

inline constexpr std::uint32_t kAccessSlot = 0x2FBB0D9A;
inline constexpr std::uint32_t kKeylessAccess = 0xEAA8AF33;
inline constexpr std::uint32_t kKnownTrackers[] = {
    0x8BC8BE8D, // Basic tracker
    0x3A402C7E, // Integrated tracker (Standard)
    0xBCD8A25F, // Advanced tracker
    0x499DEBEC, // Alternate item the WAiNK script also labels Advanced
    0x6CFDDD3E, // Military tracker
    0x2147F71C  // Additional catalog tracker listed by VISE
};
inline constexpr ULONGLONG kSeatPoll = 100;
inline constexpr std::array<ULONGLONG, 9> kCheckAt{0, 250, 500, 1000, 1500, 2500, 4000, 5000, 5600};

class Natives {
public:
    explicit Natives(const vise_host_api_v1& host) : host_(host) {}

    std::optional<vise_native_ctx_v1> Call(std::uint64_t name,
                                          std::initializer_list<std::uint64_t> cells = {}) const noexcept {
        vise_native_ctx_v1 frame{};
        frame.size = sizeof(frame);
        frame.arg_count = static_cast<std::uint32_t>(cells.size());
        std::size_t index = 0;
        for (const auto cell : cells) {
            frame.args[index++] = cell;
        }
        if (host_.invoke_native(host_.ctx, name, &frame) != VISE_OK) {
            return std::nullopt;
        }
        return frame;
    }

    Handle Entity(std::uint64_t name, std::initializer_list<std::uint64_t> cells = {}) const noexcept {
        const auto result = Call(name, cells);
        return result && result->return_count >= 2 ? Handle{result->returns[0], result->returns[1]} : Handle{};
    }

    std::optional<std::uint32_t> Scalar(std::uint64_t name,
                                         std::initializer_list<std::uint64_t> cells) const noexcept {
        const auto result = Call(name, cells);
        if (result && result->return_count != 0) {
            return static_cast<std::uint32_t>(result->returns[0]);
        }
        return std::nullopt;
    }

    std::optional<std::uint32_t> Part(Handle vehicle, std::uint32_t slot) const noexcept {
        const auto item = Scalar(native::VEHICLE::_GET_CURRENT_MOD_ITEM_IN_SLOT_ON_VEHICLE,
                                 {vehicle.first, vehicle.second, slot});
        if (!item || *item == UINT32_MAX || *item == slot) {
            return std::nullopt;
        }
        return item;
    }

    void Log(vise_log_level_t level, const char* message) const noexcept {
        host_.log(host_.ctx, level, {message, std::strlen(message)});
    }

private:
    const vise_host_api_v1& host_;
};

class Automation {
public:
    Options options{};

    [[nodiscard]] bool Due(ULONGLONG now) const noexcept {
        return (options.autoRemoveTracker || options.autoNoKeyNeeded) && now >= nextPoll_;
    }

    void Tick(const vise_host_api_v1& host, ULONGLONG now) noexcept {
        nextPoll_ = now + kSeatPoll;
        const Natives invoke(host);
        const auto ped = invoke.Entity(native::PLAYER::PLAYER_PED_ID);
        const auto vehicle = ped.valid()
            ? invoke.Entity(native::PED::GET_VEHICLE_PED_IS_USING, {ped.first, ped.second, 0}) : Handle{};
        if (!vehicle.valid() ||
            invoke.Entity(native::VEHICLE::GET_PED_IN_VEHICLE_SEAT, {vehicle.first, vehicle.second, UINT32_MAX}) != ped) {
            entry_ = {};
            return;
        }
        if (entry_.vehicle != vehicle || entry_.ped != ped) {
            entry_ = {};
            entry_.vehicle = vehicle;
            entry_.ped = ped;
            entry_.started = now;
        }

        if (entry_.check == kCheckAt.size() || now - entry_.started < kCheckAt[entry_.check]) {
            return;
        }
        // If the game missed several polls, use the latest due check once.
        while (entry_.check + 1 < kCheckAt.size() && now - entry_.started >= kCheckAt[entry_.check + 1]) {
            ++entry_.check;
        }

        const auto exists = invoke.Scalar(native::ENTITY::DOES_ENTITY_EXIST, {vehicle.first, vehicle.second});
        if (!exists || *exists != 1) {
            return;
        }

        ++entry_.check;
        if (options.autoRemoveTracker) {
            CheckTracker(invoke);
        }
        if (options.autoNoKeyNeeded) {
            CheckKeyless(invoke);
        }
    }

private:
    struct Entry {
        Handle vehicle{};
        Handle ped{};
        ULONGLONG started{};
        std::size_t check{};
        unsigned trackerAttempts{};
        std::uint32_t lastTracker{};
        bool reportedRemoval{};
        bool reportedKey{};
    };

    void CheckTracker(const Natives& invoke) noexcept {
        const auto v = entry_.vehicle;
        const auto part = invoke.Part(v, kTrackerSlot);
        if (!part) {
            return;
        }
        if (*part == 0) {
            if (entry_.lastTracker && !entry_.reportedRemoval) {
                char message[128];
                std::snprintf(message, sizeof(message),
                    "Better car selling: removed tracker 0x%08X from the driven vehicle.", entry_.lastTracker);
                invoke.Log(VISE_LOG_INFO, message);
                entry_.reportedRemoval = true;
            }
            return;
        }

        if (entry_.check == kCheckAt.size()) {
            char message[128];
            std::snprintf(message, sizeof(message),
                "Better car selling: tracker 0x%08X was still fitted at the end of the entry checks.", *part);
            invoke.Log(VISE_LOG_WARN, message);
            return;
        }
        if (entry_.trackerAttempts >= 4) {
            return;
        }

        const auto remove = [&](std::uint32_t item) {
            return invoke.Call(native::VEHICLE::_REMOVE_MOD_ITEM_FROM_VEHICLE, {v.first, v.second, item}).has_value();
        };
        if (entry_.trackerAttempts != 0) {
            // Use Kerosene's item-and-slot removal fallback after the game's
            // normal remove-by-installed-item call has had time to complete.
            for (const auto item : kKnownTrackers) {
                if (item != *part) {
                    remove(item);
                }
            }
            remove(kTrackerSlot);
        }
        if (remove(*part)) {
            entry_.lastTracker = *part;
        }
        ++entry_.trackerAttempts;
    }

    void CheckKeyless(const Natives& invoke) noexcept {
        const auto v = entry_.vehicle;
        const auto access = invoke.Part(v, kAccessSlot);
        if (!access || *access != kKeylessAccess) {
            return;
        }
        const auto needsKey = [&] {
            return invoke.Scalar(native::VEHICLE::_VEHICLE_IS_KEY_LOCKED, {v.first, v.second});
        };
        const auto locked = needsKey();
        if (!locked || *locked != 1) {
            return;
        }

        // Same three-step unlock as Kerosene. The readback checks both
        // immobilizer flags. The game still controls ignition and the engine.
        if (invoke.Call(native::VEHICLE::SET_VEHICLE_DOORS_LOCKED, {v.first, v.second, 1}) &&
            invoke.Call(native::VEHICLE::_SET_VEHICLE_NEEDS_KEYS, {v.first, v.second, 0}) &&
            invoke.Call(native::VEHICLE::_SET_VEHICLE_NEVER_UNLOCKS, {v.first, v.second, 0}) &&
            needsKey() == 0u && !entry_.reportedKey) {
            entry_.reportedKey = true;
            invoke.Log(VISE_LOG_INFO, "Better car selling: keyless immobilizer cleared for the driven vehicle.");
        }
    }

    ULONGLONG nextPoll_{};
    Entry entry_{};
};
}  // namespace vehicle_automation
