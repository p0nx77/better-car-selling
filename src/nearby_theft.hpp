#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace nearby_theft {

using Address = std::uintptr_t;

constexpr Address kReadDecoratorRva = 0x03CDA4F0;
constexpr std::array<std::uint8_t, 16> kReadDecoratorBytes{
    0x56, 0x57, 0x48, 0x83, 0xEC, 0x38, 0x83, 0x79,
    0x10, 0x00, 0x48, 0x89, 0xCE, 0x78, 0x3E, 0x48
};

constexpr Address kSaveVmContextRva = 0x03DE25E1;
constexpr std::array<std::uint8_t, 5> kSaveVmContextBytes{0x48, 0x89, 0x6C, 0x24, 0x58};
constexpr Address kSaveScriptPcRva = 0x03DE74B5;
constexpr std::array<std::uint8_t, 7> kSaveScriptPcBytes{0x48, 0x8B, 0x45, 0x48, 0x4C, 0x89, 0x20};
constexpr Address kCallNativeRva = 0x03DE7503;
constexpr std::array<std::uint8_t, 14> kCallNativeBytes{
    0x48, 0x8D, 0x8C, 0x24, 0xA8, 0x00, 0x00, 0x00, 0xC5, 0xF8, 0x77, 0x41, 0xFF, 0xD7
};
constexpr Address kNativeReturnRva = kCallNativeRva + kCallNativeBytes.size();
constexpr Address kNativeBranchRva = kCallNativeRva + 8;
constexpr std::array<std::uint8_t, 8> kNativeContextBytes{0x48, 0x8D, 0x8C, 0x24, 0xA8, 0, 0, 0};
constexpr std::array<std::uint8_t, 8> kViseDispatchPrefix{0xC5, 0xF8, 0x77, 0x4C, 0x89, 0xFA, 0x48, 0xB8};
constexpr std::array<std::uint8_t, 8> kViseDispatchTail{0xFF, 0xD0, 0xFF, 0x25, 0, 0, 0, 0};
// The optional interpreter instrumentation relocates the two stock PC stores.
constexpr std::array<std::uint8_t, 17> kPcWriterPrefix{
    0x48, 0x8B, 0x44, 0x24, 0x50, 0x8B, 0x80, 0x14, 0x01, 0x00, 0x00,
    0x89, 0x05, 0x0F, 0x00, 0x00, 0x00
};
constexpr std::array<std::uint8_t, 6> kPcWriterTail{0xFF, 0x25, 0x0A, 0, 0, 0};

constexpr std::uint32_t kTheftAreaDecorator = 0x0368AC64;
constexpr std::uint32_t kPayNSprayAreaValue = 0x12D4E021;

struct NativeContext {
    const std::uint64_t* args;
    std::uint64_t* result;
    std::int32_t argCount;
    std::int32_t reserved;
};
static_assert(offsetof(NativeContext, argCount) == 0x10);

struct CallSite {
    std::uint32_t programHash;
    std::uint32_t codeLength;
    Address offset;
};

constexpr std::array<CallSite, 3> kPayNSprayChecks{{
    {0xE47A9882, 0x0A56DD, 0x09B32F},  // Garage access check.
    {0x08D17348, 0x9D2547, 0x630905},  // Garage vehicle eligibility.
    {0x0E8E47D1, 0x44C5CF, 0x2CBD67},  // Buyer eligibility, filtered to the Pay 'n' Spray value.
}};

}  // namespace nearby_theft
