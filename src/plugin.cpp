#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <intrin.h>
#include <vise.h>

#include "nearby_theft.hpp"
#include "repeat_sale.hpp"
#include "vehicle_automation.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <cwchar>

namespace {
using Address = std::uintptr_t;

constexpr auto kGameTimestamp = 0x6AF783D4u;
constexpr Address kHeapCheckRva = 0x007CD4B0;
constexpr Address kYoungSpaceRva = 0x0ABCE178;
constexpr Address kOldSpaceRva = 0x0ABCE1E8;
// Launchers can report different image sizes. The old heap pointer is
// the highest address this plugin accesses by game-relative offset.
constexpr std::uint64_t kMinimumImageSize = kOldSpaceRva + sizeof(Address);
constexpr unsigned char kHeapCheck[] = {
    0x48, 0x8B, 0x05, 0xC1, 0x0C, 0x40, 0x0A, 0x48, 0x89, 0x1E,
    0x48, 0x8D, 0x88, 0xFF, 0xFF, 0x1F, 0x00, 0x48, 0x39, 0xD8,
    0x0F, 0x96, 0xC0, 0x48, 0x39, 0xD9, 0x0F, 0x93, 0xC1, 0x20,
    0xC1, 0x80, 0xF9, 0x01, 0x75, 0x27, 0x48, 0x2B, 0x35, 0x0D,
    0x0D, 0x40, 0x0A
};

constexpr Address kObjectTypeMask = 0x00FFFFFFFFFFFFFFull;
constexpr std::uint32_t kStoryGameModes = 0x0E8E47D1;
constexpr std::uint32_t kBuyerType = 0x1667;
constexpr std::uint32_t kQuotaListType = 0x12A9;
constexpr std::uint32_t kQuotaType = 0x0ECA;
constexpr std::uint32_t kPayNSprayKey = 0x12D4E021;
constexpr std::uint32_t kPayNSprayLabel = 0x727D30EC;
constexpr std::uint32_t kSaleUnlock = 0x9DEA54FB;
constexpr std::uint32_t kPriceRule = 0x8B79220E;
constexpr std::uint32_t kVanillaBudget = 15000;
constexpr std::uint32_t kDailyQuota = 0x10;
constexpr Address kBuyerFlags = 0x60;

constexpr std::uint32_t kSharedProgram = 0x08D17348;
constexpr std::uint32_t kShopSaleListType = 0x68C5;
constexpr std::uint32_t kShopSaleRowType = 0x657E;
constexpr std::uint32_t kPayAndSpray = 0x3DA6786C;
constexpr std::uint32_t kMosesKey = 0x9D86D5EB;
constexpr std::uint32_t kMosesLabel = 0xC43A13C2;
constexpr std::uint32_t kBuyerCooldown = 0x20;
constexpr std::uint32_t kBuyerUnavailable = 0x01;
constexpr Address kLastSaleTime = 0x8C;
constexpr std::int32_t kSaleCooldownSeconds = 30 * 60;
constexpr std::uint64_t kGetClockEpochSeconds = 0xED1BC94D87027417ull;
constexpr std::uint64_t kGetLocationType = 0xD2C1EBD7A96107A6ull;

constexpr Address kScanChunk = 512 * 1024;
constexpr Address kMaxHeapSpan = 1024ull * 1024 * 1024;
constexpr ULONGLONG kRescanDelayMs = 2000;
constexpr ULONGLONG kCooldownRescanDelayMs = 350;

struct Scan {
    Address allocation{};
    Address next{};
};

struct HeapPass {
    std::array<Scan, 2> heaps{};
    ULONGLONG nextPass{};
    bool walking{};
};

struct Session {
    const vise_host_api_v1* host{};
    vise_handle_t tick{};
    Address image{};
    bool removeDailySalesCap = true;
    bool removeSaleCooldown{};
    bool removeRepeatSaleDepreciation{};
    bool allowNearbyStolenVehicles{};
    vehicle_automation::Automation vehicles;
    HeapPass quotaScan;
    HeapPass cooldownScan;
    ULONGLONG firstTick{};
    bool reportedShopCooldown{};
    bool reportedMosesCooldown{};
    bool reportedPatch{};
    bool reportedWait{};
    bool reportedNearbyTheft{};
    bool reportedRepeatSale{};
};

Session session;

// The hook uses only its own state because script natives may run on multiple threads.
std::atomic<Address> nearbyTheftImage{};
std::atomic<bool> nearbyTheftAccepted{};
void* originalReadDecorator{};
std::atomic<Address> repeatSaleImage{};
std::atomic<std::uint64_t> repeatSaleModel{};
void* originalPushScriptFrame{};

template <std::size_t Size>
constexpr vise_str_view_t View(const char (&value)[Size]) noexcept {
    return {value, Size - 1};
}

void LoadSettings(Session& state) noexcept {
    static int moduleAnchor;
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                           GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&moduleAnchor), &module)) {
        return;
    }
    std::array<wchar_t, 32768> path{};
    const auto length = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
    if (!length || length >= path.size()) {
        return;
    }
    auto* slash = std::wcsrchr(path.data(), L'\\');
    constexpr wchar_t iniName[] = L"Better car selling.ini";
    if (!slash || path.data() + path.size() - (slash + 1) < std::ssize(iniName)) {
        return;
    }
    std::copy(std::begin(iniName), std::end(iniName), slash + 1);

    state.removeDailySalesCap =
        GetPrivateProfileIntW(L"PayNSpray", L"RemoveDailySalesCap", 1, path.data()) == 1;
    state.allowNearbyStolenVehicles =
        GetPrivateProfileIntW(L"PayNSpray", L"AllowNearbyStolenVehicles", 0, path.data()) == 1;
    state.removeSaleCooldown =
        GetPrivateProfileIntW(L"VehicleSales", L"RemoveSaleCooldown", 0, path.data()) == 1;
    state.removeRepeatSaleDepreciation =
        GetPrivateProfileIntW(L"VehicleSales", L"RemoveRepeatSaleDepreciation", 0, path.data()) == 1;
    state.vehicles.options.autoRemoveTracker =
        GetPrivateProfileIntW(L"VehicleAutomation", L"AutoRemoveTracker", 0, path.data()) == 1;
    state.vehicles.options.autoNoKeyNeeded =
        GetPrivateProfileIntW(L"VehicleAutomation", L"AutoNoKeyNeeded", 0, path.data()) == 1;
}
template <typename T>
T Read(Address address) noexcept {
    T value{};
    __try {
        std::memcpy(&value, reinterpret_cast<const void*>(address), sizeof(T));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        value = {};
    }
    return value;
}

template <std::size_t Size>
bool MatchesBytes(Address address, const std::array<std::uint8_t, Size>& expected) noexcept {
    return Read<std::array<std::uint8_t, Size>>(address) == expected;
}

Address JumpTarget(Address address) noexcept {
    return Read<std::uint8_t>(address) == 0xE9
        ? address + 5 + static_cast<Address>(Read<std::int32_t>(address + 1))
        : 0;
}

bool HasVerifiedPcWriter(Address image) noexcept {
    using namespace nearby_theft;
    const auto writer = image + kSaveScriptPcRva;
    if (MatchesBytes(writer, kSaveScriptPcBytes)) {
        return true;
    }
    const auto relocated = JumpTarget(writer);
    return relocated && MatchesBytes(relocated, kPcWriterPrefix) &&
           MatchesBytes(relocated + 17, kSaveScriptPcBytes) &&
           MatchesBytes(relocated + 24, kPcWriterTail) &&
           Read<Address>(relocated + 40) == writer + kSaveScriptPcBytes.size();
}

bool FromGameDispatcher(Address context, Address image) noexcept {
    using namespace nearby_theft;
    // rsp+0xA8 holds the native context. The interpreter's call pushes the
    // return address at rsp-8 in both stock and VISE-wrapped dispatch.
    const auto outerReturn = Read<Address>(context - 0xB0);
    if (outerReturn == image + kNativeReturnRva) {
        return true;
    }
    const auto relay = JumpTarget(image + kNativeBranchRva);
    return relay && outerReturn == relay + 18 &&
           MatchesBytes(relay, kViseDispatchPrefix) &&
           MatchesBytes(relay + 16, kViseDispatchTail) &&
           Read<Address>(relay + 24) == image + kNativeReturnRva;
}

bool IsNearbyTheftCheck(const nearby_theft::NativeContext* context) noexcept {
    using namespace nearby_theft;
    const auto image = nearbyTheftImage.load(std::memory_order_acquire);
    const auto contextAddress = reinterpret_cast<Address>(context);
    if (!image || context->argCount != 3 || !context->result || !context->args ||
        *context->result != kPayNSprayAreaValue ||
        static_cast<std::uint32_t>(context->args[2]) != kTheftAreaDecorator ||
        !FromGameDispatcher(contextAddress, image)) {
        return false;
    }

    // The interpreter saves the VM at rsp+0x58 and passes its context at rsp+0xA8.
    const auto vm = Read<Address>(contextAddress - 0x50);
    const auto stack = reinterpret_cast<Address>(context->result);
    if (!vm || Read<std::uint8_t>(vm + 0x10) != 1 || Read<Address>(vm + 0x90) != stack ||
        reinterpret_cast<Address>(context->args) + 3 * sizeof(std::uint64_t) != stack) {
        return false;
    }
    const auto frame = Read<Address>(vm + 0x48);
    if (!frame) {
        return false;
    }
    const auto pc = Read<Address>(frame);
    const auto program = Read<Address>(frame + 0x08);
    if (!program) {
        return false;
    }
    const auto base = Read<Address>(program + 0xE8);
    if (!base || pc < base) {
        return false;
    }
    const auto hash = Read<std::uint32_t>(program + 0x10);
    const auto codeLength = Read<std::uint32_t>(program + 0xF8);
    return std::any_of(kPayNSprayChecks.begin(), kPayNSprayChecks.end(),
        [&](const CallSite& site) {
            return site.programHash == hash && site.codeLength == codeLength && pc - base == site.offset;
        });
}

void ReadDecorator(nearby_theft::NativeContext* context) noexcept {
    using ReadDecoratorFn = void (*)(nearby_theft::NativeContext*);
    reinterpret_cast<ReadDecoratorFn>(originalReadDecorator)(context);
    if (IsNearbyTheftCheck(context)) {
        *context->result = 0;
        nearbyTheftAccepted.store(true, std::memory_order_relaxed);
    }
}

bool InstallNearbyTheftHook(const Session& state) noexcept {
    using namespace nearby_theft;
    const auto& host = *state.host;
    constexpr auto requiredSize =
        offsetof(vise_host_api_v1, register_hook) + sizeof(vise_host_api_v1::register_hook);
    if (host.abi_minor < 6 || host.size < requiredSize || !host.register_hook ||
        !MatchesBytes(state.image + kSaveVmContextRva, kSaveVmContextBytes) ||
        !MatchesBytes(state.image + kCallNativeRva, kNativeContextBytes) ||
        !HasVerifiedPcWriter(state.image)) {
        return false;
    }

    nearbyTheftImage.store(state.image, std::memory_order_release);
    const vise_hook_desc_v1 hook{
        sizeof(hook), 0, kReadDecoratorRva, reinterpret_cast<void*>(&ReadDecorator), &originalReadDecorator,
        kReadDecoratorBytes.data(), static_cast<std::uint32_t>(kReadDecoratorBytes.size()), 0
    };
    // VISE owns the hook and removes it before plugin shutdown.
    vise_handle_t handle{};
    return host.register_hook(host.ctx, &hook, &handle) == VISE_OK;
}

std::uint64_t RepeatPriceModel(Address vm, Address program, std::uint32_t entry) noexcept {
    using namespace repeat_sale;
    if (Read<std::uint32_t>(program + 0x10) != kHistoryProgram ||
        Read<std::uint32_t>(program + 0xF8) != kHistoryProgramSize ||
        Read<std::uint8_t>(vm + 0x10) != 1) {
        return 0;
    }

    const auto historyBase = Read<Address>(program + 0xE8);
    const auto frame = Read<Address>(vm + 0x48);
    const auto stack = Read<Address>(vm + 0x90);
    // The lookup receives the history object, category key, and model.
    if (!historyBase || !frame || !stack || Read<std::uint32_t>(stack - 16) != kSoldModelKey) {
        return 0;
    }

    const auto pricingProgram = Read<Address>(frame + 8);
    if (Read<std::uint32_t>(pricingProgram + 0x10) != kSharedProgram ||
        Read<std::uint32_t>(pricingProgram + 0xF8) != kPricingProgramSize) {
        return 0;
    }
    const auto pricingBase = Read<Address>(pricingProgram + 0xE8);
    const auto pricingPc = Read<Address>(frame);
    if (!pricingBase || pricingPc < pricingBase ||
        std::find(kPricingResumes.begin(), kPricingResumes.end(), pricingPc - pricingBase) ==
            kPricingResumes.end()) {
        return 0;
    }
    if (!MatchesBytes(pricingPc - kPricingHistoryCall.size(), kPricingHistoryCall) ||
        !MatchesBytes(historyBase + kReturnFalse, kFalseBytes)) {
        return 0;
    }
    // The garage calls through a proxy. Map previews can call the history
    // store directly through the same pricing interface.
    const auto target = historyBase + entry;
    switch (entry) {
    case kHistoryProxy:
        return MatchesBytes(target, kProxyBytes) ? Read<std::uint64_t>(stack - 8) : 0;
    case kHistoryWrapper:
        return MatchesBytes(target, kWrapperBytes) ? Read<std::uint64_t>(stack - 8) : 0;
    case kHistoryLookup:
        return MatchesBytes(target, kLookupBytes) ? Read<std::uint64_t>(stack - 8) : 0;
    default:
        return 0;
    }
}

void PushScriptFrame(Address vm, Address program, std::uint32_t entry) noexcept {
    using namespace repeat_sale;
    if ((entry == kHistoryProxy || entry == kHistoryWrapper || entry == kHistoryLookup) &&
        reinterpret_cast<Address>(_ReturnAddress()) ==
            repeatSaleImage.load(std::memory_order_acquire) + kVirtualReturnRva) {
        // Run the game's existing three-argument false return. The normal pricing
        // branch still selects the buyer's rule and computes the final payout.
        const auto model = RepeatPriceModel(vm, program, entry);
        if (model) {
            entry = kReturnFalse;
            repeatSaleModel.store(model, std::memory_order_relaxed);
        }
    }
    using PushFrameFn = void (*)(Address, Address, std::uint32_t);
    reinterpret_cast<PushFrameFn>(originalPushScriptFrame)(vm, program, entry);
}

bool InstallRepeatSaleHook(const Session& state) noexcept {
    using namespace repeat_sale;
    const auto& host = *state.host;
    constexpr auto requiredSize =
        offsetof(vise_host_api_v1, register_hook) + sizeof(vise_host_api_v1::register_hook);
    if (host.abi_minor < 6 || host.size < requiredSize || !host.register_hook ||
        !MatchesBytes(state.image + kVirtualCallRva, kVirtualCallBytes)) {
        return false;
    }
    repeatSaleImage.store(state.image, std::memory_order_release);
    const vise_hook_desc_v1 hook{
        sizeof(hook), 0, kPushFrameRva, reinterpret_cast<void*>(&PushScriptFrame), &originalPushScriptFrame,
        kPushFrameBytes.data(), static_cast<std::uint32_t>(kPushFrameBytes.size()), 0
    };
    vise_handle_t handle{};
    return host.register_hook(host.ctx, &hook, &handle) == VISE_OK;
}

bool IsTypeRecord(Address record, std::uint32_t index, std::uint32_t programHash) noexcept {
    if (record < 0x10000 || (record & 7) != 0 || record > 0x00007FFFFFFFFFAFull ||
        Read<std::uint32_t>(record + 0x1C) != index) {
        return false;
    }

    const auto program = Read<Address>(record + 0x50);
    const auto records = Read<Address>(program + 0x30);
    return program && Read<std::uint32_t>(program + 0x10) == programHash &&
           records && record == records + 0x88ull * index;
}

bool HasType(Address object, std::uint32_t index, std::uint32_t programHash = kStoryGameModes) noexcept {
    return object && (object & 7) == 0 &&
           IsTypeRecord(Read<Address>(object) & kObjectTypeMask, index, programHash);
}

bool MatchesBuyer(Address buyer) noexcept {
    if (!HasType(buyer, kBuyerType) ||
        Read<std::uint32_t>(buyer + 0x18) != kPayNSprayLabel ||
        Read<std::uint32_t>(buyer + 0x30) != kPayNSprayKey ||
        !Read<Address>(buyer + 0x08)) {
        return false;
    }

    // The story builder gives these shops one quota tier. Require it to be
    // attached and active before touching the buyer's runtime flags.
    const auto list = Read<Address>(buyer + 0x70);
    if (!HasType(list, kQuotaListType) || Read<std::uint32_t>(list + 0x10) != 1) {
        return false;
    }
    const auto tiers = Read<Address>(list + 0x08);
    if (!tiers || Read<std::uint32_t>(tiers + 0x08) == 0 ||
        Read<std::uint32_t>(tiers + 0x10) != sizeof(Address)) {
        return false;
    }
    const auto tier = Read<Address>(tiers + 0x28);
    return HasType(tier, kQuotaType) && Read<std::uint8_t>(tier + 0x08) == 1 &&
           Read<std::uint32_t>(tier + 0x0C) == kSaleUnlock &&
           Read<std::uint32_t>(tier + 0x10) == kPriceRule &&
           Read<std::uint32_t>(tier + 0x18) == kVanillaBudget &&
           Read<std::uint32_t>(tier + 0x1C) == 0x7FFFFFFF;
}

bool DisableQuota(Address buyer) noexcept {
    if (!MatchesBuyer(buyer)) {
        return false;
    }

    const auto address = buyer + kBuyerFlags;
    const auto flags = Read<std::uint32_t>(address);
    if ((flags & kDailyQuota) == 0) {
        return false;
    }

    // The game's periodic buyer update clears its cached quota state and
    // refreshes the map. Keep that path and all other buyer flags intact.
    __try {
        return static_cast<std::uint32_t>(InterlockedCompareExchange(
                   reinterpret_cast<volatile LONG*>(address),
                   static_cast<LONG>(flags & ~kDailyQuota),
                   static_cast<LONG>(flags))) == flags;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::uint32_t ReadNative(std::uint64_t hash) noexcept {
    vise_native_ctx_v1 context{};
    context.size = sizeof(context);
    if (session.host->invoke_native(session.host->ctx, hash, &context) != VISE_OK ||
        context.return_count == 0) {
        return 0;
    }
    return static_cast<std::uint32_t>(context.returns[0]);
}

bool IsPayNSprayLocation(std::uint32_t location) noexcept {
    if (!location) {
        return false;
    }
    vise_native_ctx_v1 context{};
    context.size = sizeof(context);
    context.arg_count = 1;
    context.args[0] = location;
    return session.host->invoke_native(session.host->ctx, kGetLocationType, &context) == VISE_OK &&
           context.return_count != 0 && static_cast<std::uint32_t>(context.returns[0]) == kPayAndSpray;
}

bool ExpireSaleTime(Address address, std::int32_t now) noexcept {
    const auto timestamp = Read<std::int32_t>(address);
    if (now <= kSaleCooldownSeconds || timestamp <= now - kSaleCooldownSeconds || timestamp > now) {
        return false;
    }
    // Leave a valid timestamp for the normal expiry and shop-refresh callbacks.
    __try {
        return InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(address),
                                          now - kSaleCooldownSeconds, timestamp) == timestamp;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool ExpireShopSales(Address list, std::uint32_t count) noexcept {
    if (!HasType(list, kShopSaleListType, kSharedProgram)) {
        return false;
    }

    const auto rows = Read<Address>(list + 0x08);
    if (!rows || Read<std::uint32_t>(rows + 0x08) < count ||
        Read<std::uint32_t>(rows + 0x10) != 8 ||
        !IsTypeRecord(Read<Address>(rows + 0x20), kShopSaleRowType, kSharedProgram)) {
        return false;
    }

    const auto now = static_cast<std::int32_t>(ReadNative(kGetClockEpochSeconds));
    bool expired = false;
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto row = rows + 0x28 + i * 8ull;
        if (IsPayNSprayLocation(Read<std::uint32_t>(row)) && ExpireSaleTime(row + 4, now)) {
            expired = true;
        }
    }
    return expired;
}

bool ExpireMosesSale(Address buyer) noexcept {
    constexpr auto flagMask = kBuyerCooldown | kBuyerUnavailable;
    if (!HasType(buyer, kBuyerType) ||
        Read<std::uint32_t>(buyer + 0x18) != kMosesLabel ||
        !Read<Address>(buyer + 0x08) ||
        !Read<std::uint32_t>(buyer + kLastSaleTime) ||
        (Read<std::uint32_t>(buyer + kBuyerFlags) & flagMask) != kBuyerCooldown) {
        return false;
    }

    return ExpireSaleTime(buyer + kLastSaleTime,
                          static_cast<std::int32_t>(ReadNative(kGetClockEpochSeconds)));
}

bool ScanCooldownChunk(Address first, Address end, Address readableEnd) noexcept {
    __try {
        for (auto object = first; object < end && readableEnd - object >= 0x18; object += 8) {
            const auto words = reinterpret_cast<const std::uint32_t*>(object);
            const auto count = words[0x10 / 4];
            if (count > 0 && count <= 64 && words[0x14 / 4] != 0 &&
                ExpireShopSales(object, count) && !session.reportedShopCooldown) {
                session.reportedShopCooldown = true;
                session.host->log(session.host->ctx, VISE_LOG_INFO,
                    View("Better car selling: Pay 'n' Spray post-sale cooldown expired."));
            }
            if (readableEnd - object >= 0x90 && words[0x30 / 4] == kMosesKey &&
                ExpireMosesSale(object) && !session.reportedMosesCooldown) {
                session.reportedMosesCooldown = true;
                session.host->log(session.host->ctx, VISE_LOG_INFO,
                    View("Better car selling: Moses post-sale cooldown expired."));
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        // The range may have been returned to the allocator.
    }
    return false;
}

bool ScanQuotaChunk(Address first, Address end, Address readableEnd) noexcept {
    bool patched = false;
    __try {
        for (Address buyer = first; buyer < end && readableEnd - buyer >= 0x78; buyer += 8) {
            auto words = reinterpret_cast<const std::uint32_t*>(buyer);
            if (words[0x30 / 4] == kPayNSprayKey && words[0x18 / 4] == kPayNSprayLabel &&
                (words[kBuyerFlags / 4] & kDailyQuota) != 0 && DisableQuota(buyer)) {
                patched = true;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        // The range may have been returned to the allocator.
    }
    return patched;
}

Address HeapAllocation(Address global) noexcept {
    const auto start = Read<Address>(global);
    MEMORY_BASIC_INFORMATION info{};
    if (!start || !VirtualQuery(reinterpret_cast<void*>(start), &info, sizeof(info))) {
        return 0;
    }
    return reinterpret_cast<Address>(info.AllocationBase);
}

void BeginPass(HeapPass& pass) noexcept {
    const auto young = HeapAllocation(session.image + kYoungSpaceRva);
    const auto old = HeapAllocation(session.image + kOldSpaceRva);
    pass.heaps = {{{young, young}, {old, old == young ? 0 : old}}};
}

using ScanChunk = bool (*)(Address, Address, Address) noexcept;

bool Advance(Scan& scan, ScanChunk inspect) noexcept {
    MEMORY_BASIC_INFORMATION info{};
    if (scan.next - scan.allocation >= kMaxHeapSpan ||
        !VirtualQuery(reinterpret_cast<void*>(scan.next), &info, sizeof(info)) ||
        reinterpret_cast<Address>(info.AllocationBase) != scan.allocation) {
        scan.next = 0;
        return false;
    }

    const auto regionEnd = reinterpret_cast<Address>(info.BaseAddress) + info.RegionSize;
    if (info.State != MEM_COMMIT || info.Protect != PAGE_READWRITE) {
        scan.next = regionEnd;
        return false;
    }

    const auto chunkEnd = std::min({regionEnd, scan.next + kScanChunk, scan.allocation + kMaxHeapSpan});
    const bool patched = inspect(scan.next, chunkEnd, regionEnd);
    scan.next = chunkEnd;
    return patched;
}

void VISE_CALL OnTick(void*, double) {
    if (!session.reportedNearbyTheft && nearbyTheftAccepted.load(std::memory_order_relaxed)) {
        session.reportedNearbyTheft = true;
        session.host->log(session.host->ctx, VISE_LOG_INFO,
            View("Better car selling: ignored the Pay 'n' Spray nearby-theft restriction."));
    }
    const auto model = repeatSaleModel.load(std::memory_order_relaxed);
    if (!session.reportedRepeatSale && model) {
        session.reportedRepeatSale = true;
        char message[128];
        std::snprintf(message, sizeof(message),
            "Better car selling: applied the repeat-sale pricing override for model 0x%016llX.",
            static_cast<unsigned long long>(model));
        session.host->log(session.host->ctx, VISE_LOG_INFO, {message, std::strlen(message)});
    }
    const auto now = GetTickCount64();
    const bool quotaDue = session.removeDailySalesCap && now >= session.quotaScan.nextPass;
    const bool cooldownDue = session.removeSaleCooldown && now >= session.cooldownScan.nextPass;
    const bool vehicleDue = session.vehicles.Due(now);
    if (!quotaDue && !vehicleDue && !cooldownDue) {
        return;
    }
    int32_t natives = 0;
    if (session.host->query_capability(session.host->ctx, View("natives"), &natives) != VISE_OK ||
        !natives) {
        return;
    }
    // A matched image can exist while the host is still on its fallback clock.
    // Only inspect managed objects during a real game script callback.
    constexpr std::uint64_t getThisThreadId = 0x9410969FAAADA3CBull;
    // VISE's live trampoline publishes all four return slots even for scalar natives.
    const auto threadId = ReadNative(getThisThreadId);
    if (threadId == 0 || threadId == UINT32_MAX) {
        return;
    }

    if (vehicleDue) {
        session.vehicles.Tick(*session.host, now);
    }
    if (cooldownDue) {
        auto& pass = session.cooldownScan;
        if (!pass.walking) {
            BeginPass(pass);
            pass.walking = true;
        }
        auto heap = std::find_if(pass.heaps.begin(), pass.heaps.end(),
                                 [](const Scan& scan) { return scan.next != 0; });
        if (heap != pass.heaps.end()) {
            Advance(*heap, ScanCooldownChunk);
        } else {
            pass.walking = false;
            pass.nextPass = now + kCooldownRescanDelayMs;
        }
    }
    if (!quotaDue) {
        return;
    }

    if (!session.firstTick) {
        session.firstTick = now;
    }
    auto& pass = session.quotaScan;
    if (!pass.walking) {
        BeginPass(pass);
        pass.walking = true;
    }

    for (auto& heap : pass.heaps) {
        if (!heap.next) {
            continue;
        }
        if (Advance(heap, ScanQuotaChunk) && !session.reportedPatch) {
            session.reportedPatch = true;
            session.host->log(session.host->ctx, VISE_LOG_INFO,
                View("Better car selling: Pay 'n' Spray daily sales quota disabled."));
        }
        return;
    }

    pass.walking = false;
    pass.nextPass = now + kRescanDelayMs;
    if (!session.reportedPatch && !session.reportedWait && now - session.firstTick >= 30000) {
        session.reportedWait = true;
        session.host->log(session.host->ctx, VISE_LOG_INFO,
            View("Better car selling: waiting for the verified story-mode buyer."));
    }
}
}  // namespace

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info) {
    constexpr std::size_t requiredSize =
        offsetof(vise_host_api_v1, target_image) + sizeof(vise_host_api_v1::target_image);
    if (!host || host->size < requiredSize || host->abi_major != VISE_ABI_MAJOR ||
        host->abi_minor < 2) {
        return VISE_ERR_ABI_MISMATCH;
    }
    if (!info || !host->target_image || !host->register_tick || !host->unregister_tick ||
        !host->log || !host->query_capability || !host->invoke_native) {
        return VISE_ERR_INVALID_ARG;
    }
    if (session.host) {
        return VISE_ERR_ALREADY_REGISTERED;
    }

    vise_target_image_info_v1 image{};
    image.size = sizeof(image);
    const auto result = host->target_image(host->ctx, &image);
    if (result != VISE_OK) {
        return result;
    }
    if (!image.base_address || image.coff_timestamp != kGameTimestamp || image.image_size < kMinimumImageSize ||
        !image.build.data || image.build.len != 7 || std::memcmp(image.build.data, "1.0.2.1", 7) != 0 ||
        Read<std::array<unsigned char, sizeof(kHeapCheck)>>(image.base_address + kHeapCheckRva) !=
            std::to_array(kHeapCheck)) {
        host->log(host->ctx, VISE_LOG_WARN,
            View("Better car selling: unsupported game image or changed heap layout."));
        return VISE_ERR_NOT_SUPPORTED;
    }

    session = {};
    session.image = image.base_address;
    session.host = host;
    LoadSettings(session);
    nearbyTheftAccepted.store(false, std::memory_order_relaxed);
    repeatSaleModel.store(0, std::memory_order_relaxed);
    const auto tickResult = host->register_tick(host->ctx, OnTick, nullptr, &session.tick);
    if (tickResult != VISE_OK) {
        session = {};
        return tickResult;
    }

    *info = {sizeof(*info), VISE_ABI_MAJOR, 2, View("Better car selling"),
             View("1.4.3"), View("p0nx77")};
    host->log(host->ctx, VISE_LOG_INFO,
        View("Better car selling: loaded for GTA VI 1.0.2.1."));
    char options[224];
    std::snprintf(options, sizeof(options),
        "Better car selling settings: quota=%s, auto tracker=%s, auto keyless=%s, sale cooldown removal=%s, nearby stolen vehicles=%s, repeat-sale depreciation removal=%s.",
        session.removeDailySalesCap ? "on" : "off",
        session.vehicles.options.autoRemoveTracker ? "on" : "off",
        session.vehicles.options.autoNoKeyNeeded ? "on" : "off",
        session.removeSaleCooldown ? "on" : "off",
        session.allowNearbyStolenVehicles ? "on" : "off",
        session.removeRepeatSaleDepreciation ? "on" : "off");
    host->log(host->ctx, VISE_LOG_INFO, {options, std::strlen(options)});
    if (session.allowNearbyStolenVehicles) {
        if (InstallNearbyTheftHook(session)) {
            host->log(host->ctx, VISE_LOG_INFO,
                View("Better car selling: Pay 'n' Spray nearby-theft hook installed."));
        } else {
            host->log(host->ctx, VISE_LOG_WARN,
                View("Better car selling: Pay 'n' Spray nearby-theft hook unavailable on this host or image."));
        }
    }
    if (session.removeRepeatSaleDepreciation) {
        if (InstallRepeatSaleHook(session)) {
            host->log(host->ctx, VISE_LOG_INFO,
                View("Better car selling: repeat-sale pricing hook installed."));
        } else {
            host->log(host->ctx, VISE_LOG_WARN,
                View("Better car selling: repeat-sale pricing hook unavailable on this host or image."));
        }
    }
    return VISE_OK;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host) {
    if (host == session.host && host) {
        host->unregister_tick(host->ctx, session.tick);
        session = {};
    }
}
