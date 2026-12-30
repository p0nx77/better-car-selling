#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <vise.h>

#include "../src/nearby_theft.hpp"
#include "../src/repeat_sale.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

using Address = std::uintptr_t;
namespace {
constexpr std::uint64_t stockImageSize = 0x0B06D000;
constexpr std::uint64_t alternateImageSize = 0x0B073000;
constexpr std::uint64_t minimumImageSize = 0x0ABCE1F0;
constexpr unsigned char stockAllocatorProbe[] = {
    0x48, 0x8B, 0x05, 0xC1, 0x0C, 0x40, 0x0A, 0x48, 0x89, 0x1E,
    0x48, 0x8D, 0x88, 0xFF, 0xFF, 0x1F, 0x00, 0x48, 0x39, 0xD8,
    0x0F, 0x96, 0xC0, 0x48, 0x39, 0xD9, 0x0F, 0x93, 0xC1, 0x20,
    0xC1, 0x80, 0xF9, 0x01, 0x75, 0x27, 0x48, 0x2B, 0x35, 0x0D,
    0x0D, 0x40, 0x0A
};

void Require(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

template <typename T>
void Put(Address address, T value) {
    std::memcpy(reinterpret_cast<void*>(address), &value, sizeof(T));
}

template <typename T>
T Get(Address address) {
    T value{};
    std::memcpy(&value, reinterpret_cast<void*>(address), sizeof(T));
    return value;
}

struct Host {
    Address image{};
    std::uint64_t imageSize = stockImageSize;
    uint32_t stamp = 0x6AF783D4;
    bool scriptTick = false;
    uint32_t nativeResultSlots = VISE_NATIVE_MAX_RETURNS;
    vise_tick_fn tick{};
    void* user{};
    unsigned activations{};
    bool sawSettings{};
    bool readAutomation{};
    bool readCooldown{};
    bool returnClock = true;
    unsigned cooldownActivations{};
    bool readNearbyTheft{};
    bool supportsHooks{};
    bool hookRefused{};
    unsigned nearbyTheftActivations{};
    void* decoratorHook{};
    bool readRepeatSale{};
    bool repeatSaleRefused{};
    unsigned repeatSaleActivations{};
    void* pricingHook{};
};

void VISE_CALL Log(void* ctx, vise_log_level_t, vise_str_view_t view) {
    std::printf("%.*s\n", static_cast<int>(view.len), view.data);
    const std::string_view message(view.data, view.len);
    auto& host = *static_cast<Host*>(ctx);
    if (message.find("quota disabled") != std::string_view::npos) {
        ++host.activations;
    }
    if (message.find("post-sale cooldown expired") != std::string_view::npos) {
        ++host.cooldownActivations;
    }
    if (message.find("nearby-theft hook unavailable") != std::string_view::npos) {
        host.hookRefused = true;
    }
    if (message.find("ignored the Pay 'n' Spray nearby-theft restriction") != std::string_view::npos) {
        ++host.nearbyTheftActivations;
    }
    if (message.find("repeat-sale pricing hook unavailable") != std::string_view::npos) {
        host.repeatSaleRefused = true;
    }
    if (message.find("applied the repeat-sale pricing override") != std::string_view::npos) {
        ++host.repeatSaleActivations;
    }
    if (message.find("settings: quota=on") != std::string_view::npos) {
        host.sawSettings = true;
        host.readAutomation = message.find("auto tracker=on, auto keyless=on") != std::string_view::npos;
        host.readCooldown = message.find("sale cooldown removal=on") != std::string_view::npos;
        host.readNearbyTheft = message.find("nearby stolen vehicles=on") != std::string_view::npos;
        host.readRepeatSale = message.find("repeat-sale depreciation removal=on") != std::string_view::npos;
    }
}

vise_status_t VISE_CALL Target(void* ctx, vise_target_image_info_v1* info) {
    auto& host = *static_cast<Host*>(ctx);
    *info = {sizeof(*info), host.stamp, host.image, host.imageSize, {"1.0.2.1", 7}};
    return VISE_OK;
}

vise_status_t VISE_CALL Query(void* ctx, vise_str_view_t name, int32_t* out) {
    Require(ctx != nullptr, "capability query has a host");
    *out = std::string_view(name.data, name.len) == "natives";
    return VISE_OK;
}

constexpr uint32_t currentTime = 1565295220;
constexpr uint32_t saleTime = currentTime - 13;
constexpr uint32_t expiredTime = currentTime - 1800;
constexpr uint32_t waxmanIsland = 0xC9EF827F;
constexpr uint32_t downtown = 0xA8638F41;
constexpr uint32_t unrelatedShop = 0x263E0D6A;

vise_status_t VISE_CALL Invoke(void* ctx, uint64_t hash, vise_native_ctx_v1* frame) {
    if (hash == 0xED1BC94D87027417ull) {
        Require(frame->arg_count == 0, "clock native takes no arguments");
        frame->return_count = static_cast<Host*>(ctx)->returnClock ? VISE_NATIVE_MAX_RETURNS : 0;
        frame->returns[0] = currentTime;
        return VISE_OK;
    }
    if (hash == 0xD2C1EBD7A96107A6ull) {
        Require(frame->arg_count == 1, "location-type native takes one packed hash");
        const auto location = frame->args[0];
        frame->returns[0] = location == waxmanIsland || location == downtown ? 0x3DA6786Cu : 0x15u;
        frame->return_count = VISE_NATIVE_MAX_RETURNS;
        return VISE_OK;
    }
    if (hash == 0x6471F11FF69D8A77ull) {
        Require(frame->arg_count == 0, "player ped requires no arguments");
        frame->return_count = VISE_NATIVE_MAX_RETURNS;
        return VISE_OK;  // The fixture does not put a player in a vehicle.
    }
    Require(hash == 0x9410969FAAADA3CBull && frame->arg_count == 0, "script context native ABI");
    if (!static_cast<Host*>(ctx)->scriptTick) {
        return VISE_ERR_UNAVAILABLE;
    }
    frame->return_count = static_cast<Host*>(ctx)->nativeResultSlots;
    frame->returns[0] = 123;
    return VISE_OK;
}

vise_status_t VISE_CALL Register(void* ctx, vise_tick_fn fn, void* user, vise_handle_t* out) {
    auto& host = *static_cast<Host*>(ctx);
    host.tick = fn;
    host.user = user;
    out->id = 42;
    return VISE_OK;
}

vise_status_t VISE_CALL Unregister(void* ctx, vise_handle_t handle) {
    auto& host = *static_cast<Host*>(ctx);
    Require(handle.id == 42, "wrong tick handle during shutdown");
    host.tick = nullptr;
    return VISE_OK;
}

void FixtureReadDecorator(nearby_theft::NativeContext* context) {
    *context->result = context->args[0];  // Supplies the unmodified native result.
}

std::uint32_t pricingEntry{};
unsigned originalFrameCalls{};

void FixturePushScriptFrame(Address, Address, std::uint32_t entry) {
    pricingEntry = entry;
    ++originalFrameCalls;
}

vise_status_t VISE_CALL RegisterHook(void* ctx, const vise_hook_desc_v1* hook, vise_handle_t* out) {
    auto& host = *static_cast<Host*>(ctx);
    if (hook->target_rva == repeat_sale::kPushFrameRva) {
        Require(host.supportsHooks && hook->expected_len == repeat_sale::kPushFrameBytes.size() &&
                std::memcmp(hook->expected, repeat_sale::kPushFrameBytes.data(), hook->expected_len) == 0 &&
                Get<decltype(repeat_sale::kPushFrameBytes)::value_type>(host.image + hook->target_rva) ==
                    repeat_sale::kPushFrameBytes.front(),
                "register the verified script frame hook");
        host.pricingHook = hook->detour;
        *hook->original = reinterpret_cast<void*>(&FixturePushScriptFrame);
        out->id = 52;
        return VISE_OK;
    }
    Require(host.supportsHooks && hook->target_rva == nearby_theft::kReadDecoratorRva &&
            hook->expected_len == nearby_theft::kReadDecoratorBytes.size() &&
            std::memcmp(hook->expected, nearby_theft::kReadDecoratorBytes.data(), hook->expected_len) == 0,
            "register the verified decorator native hook");
    host.decoratorHook = hook->detour;
    *hook->original = reinterpret_cast<void*>(&FixtureReadDecorator);
    out->id = 51;
    return VISE_OK;
}

using NativeHandler = void (*)(nearby_theft::NativeContext*);

void FixtureViseDispatch(nearby_theft::NativeContext* context, NativeHandler handler) {
    handler(context);
}

void WriteJump(Address from, Address to) {
    Put(from, std::uint8_t{0xE9});
    Put(from + 1, static_cast<std::int32_t>(to - (from + 5)));
}

constexpr Address nativeDispatchPreparationLength = 44;

void PrepareNativeDispatch(Address image, bool wrapped) {
    using namespace nearby_theft;
    constexpr auto codePage = Address{0x3DE7000};
    constexpr auto framePage = Address{0x3DE2000};
    Require(VirtualAlloc(reinterpret_cast<void*>(image + codePage), 0x1000, MEM_COMMIT, PAGE_READWRITE) &&
            VirtualAlloc(reinterpret_cast<void*>(image + framePage), 0x1000, MEM_COMMIT, PAGE_READWRITE),
            "commit script native dispatch fixture pages");
    Put(image + kSaveVmContextRva, kSaveVmContextBytes);
    Put(image + kSaveScriptPcRva, kSaveScriptPcBytes);
    // Assemble the same native context and VM frame slots as the game's dispatcher.
    constexpr unsigned char prepare[] = {
        0x41, 0x57,                                // push r15
        0x48, 0x81, 0xEC, 0xD0, 0x00, 0x00, 0x00,  // sub rsp, 0xd0
        0x49, 0x89, 0xCF,                          // mov r15, rcx
        0x48, 0x89, 0x54, 0x24, 0x58,              // mov [rsp+0x58], rdx
        0x4C, 0x89, 0x84, 0x24, 0xA8, 0, 0, 0,    // mov [rsp+0xa8], r8
        0x4C, 0x89, 0x8C, 0x24, 0xB0, 0, 0, 0,    // mov [rsp+0xb0], r9
        0xC7, 0x84, 0x24, 0xB8, 0, 0, 0, 3, 0, 0, 0  // mov dword ptr [rsp+0xb8], 3
    };
    constexpr unsigned char finish[] = {
        0x48, 0x81, 0xC4, 0xD0, 0x00, 0x00, 0x00,  // add rsp, 0xd0
        0x41, 0x5F,                                // pop r15
        0xC3                                       // ret
    };
    static_assert(sizeof(prepare) == nativeDispatchPreparationLength);
    static_assert(kCallNativeRva - kSaveScriptPcRva > sizeof(prepare) + kSaveScriptPcBytes.size());
    std::memcpy(reinterpret_cast<void*>(image + kCallNativeRva - sizeof(prepare)), prepare, sizeof(prepare));
    Put(image + kCallNativeRva, kCallNativeBytes);
    std::memcpy(reinterpret_cast<void*>(image + kNativeReturnRva), finish, sizeof(finish));
    if (wrapped) {
        const auto scriptPcWriter = image + codePage + 0xA00;
        WriteJump(image + kSaveScriptPcRva, scriptPcWriter);
        Put(image + kSaveScriptPcRva + 5, std::uint16_t{0x9090});
        Put(scriptPcWriter, kPcWriterPrefix);
        Put(scriptPcWriter + 17, kSaveScriptPcBytes);
        Put(scriptPcWriter + 24, kPcWriterTail);
        Put(scriptPcWriter + 40, image + kSaveScriptPcRva + kSaveScriptPcBytes.size());

        const auto nativeRelay = image + codePage + 0xA80;
        WriteJump(image + kNativeBranchRva, nativeRelay);
        Put(nativeRelay, kViseDispatchPrefix);
        Put(nativeRelay + 8, reinterpret_cast<Address>(&FixtureViseDispatch));
        Put(nativeRelay + 16, kViseDispatchTail);
        Put(nativeRelay + 24, image + kNativeReturnRva);
    }
    DWORD oldProtect{};
    Require(VirtualProtect(reinterpret_cast<void*>(image + codePage), 0x1000, PAGE_EXECUTE_READ, &oldProtect) &&
            FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(image + codePage), 0x1000),
            "make the fixture dispatcher executable");
}

void CheckNearbyTheft(Host& host) {
    using namespace nearby_theft;
    using DispatchFn = void (*)(void*, Address, const uint64_t*, uint64_t*);
    const auto dispatch =
        reinterpret_cast<DispatchFn>(host.image + kCallNativeRva - nativeDispatchPreparationLength);

    alignas(8) unsigned char vm[0x98]{};
    alignas(8) unsigned char program[0x100]{};
    std::array<Address, 2> frame{0, reinterpret_cast<Address>(program)};
    const auto machine = reinterpret_cast<Address>(vm);
    const auto programAddress = reinterpret_cast<Address>(program);
    const auto scriptBase = Address{0x100000};
    Put(machine + 0x10, std::uint8_t{1});
    Put(machine + 0x48, reinterpret_cast<Address>(frame.data()));
    Put(programAddress + 0xE8, scriptBase);

    const auto call = [&](uint64_t nativeResult, uint64_t decorator) {
        std::array<uint64_t, 4> stack{nativeResult, 0, decorator, 0};
        Put(machine + 0x90, reinterpret_cast<Address>(&stack[3]));
        dispatch(host.decoratorHook, machine, stack.data(), &stack[3]);
        Require(stack[2] == decorator, "the vehicle decorator argument remains intact");
        return stack[3];
    };

    for (const auto site : kPayNSprayChecks) {
        Put(programAddress + 0x10, site.programHash);
        Put(programAddress + 0xF8, site.codeLength);
        frame[0] = scriptBase + site.offset;
        Require(call(kPayNSprayAreaValue, kTheftAreaDecorator) == 0, "allow across all three access and sale checks");
        Require(call(kPayNSprayAreaValue, kTheftAreaDecorator + 1) == kPayNSprayAreaValue, "other decorator preserved");
        Require(call(0x9D86D5EB, kTheftAreaDecorator) == 0x9D86D5EB, "other buyer value preserved");
        Require(call(0, kTheftAreaDecorator) == 0, "untagged car preserved");

        frame[0] += 8;
        Require(call(kPayNSprayAreaValue, kTheftAreaDecorator) == kPayNSprayAreaValue,
                "same native at another script instruction remains stock");
        frame[0] -= 8;
        Put(programAddress + 0xF8, site.codeLength + 1);
        Require(call(kPayNSprayAreaValue, kTheftAreaDecorator) == kPayNSprayAreaValue, "different script build preserved");
        Put(programAddress + 0xF8, site.codeLength);
        Put(programAddress + 0x10, site.programHash + 1);
        Require(call(kPayNSprayAreaValue, kTheftAreaDecorator) == kPayNSprayAreaValue, "different script preserved");
    }

    std::array<uint64_t, 3> args{kPayNSprayAreaValue, 0, kTheftAreaDecorator};
    uint64_t result{};
    NativeContext context{args.data(), &result, 3, 0};
    reinterpret_cast<void (*)(NativeContext*)>(host.decoratorHook)(&context);
    Require(result == kPayNSprayAreaValue, "direct native invocation remains stock");
    host.tick(host.user, 0.016);
    host.tick(host.user, 0.016);
    Require(host.nearbyTheftActivations == 1, "log the first successful nearby-theft check once");
}

void PreparePricingDispatch(Address image) {
    using namespace repeat_sale;
    Require(VirtualAlloc(reinterpret_cast<void*>(image + 0x3DE5000), 0x1000, MEM_COMMIT, PAGE_READWRITE),
            "commit pricing caller fixture page");
    Put(image + kPushFrameRva, kPushFrameBytes);
    Put(image + kVirtualCallRva, kVirtualCallBytes);
}

void CheckRepeatSalePricing(Host& host) {
    using namespace repeat_sale;
    const auto dispatchAddress = host.image + kVirtualReturnRva - 16;
    // A real call puts the game's virtual-dispatch return address on the stack.
    constexpr std::array<std::uint8_t, 21> dispatchCode{
        0x48, 0x83, 0xEC, 0x28, 0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xD0,
        0x48, 0x83, 0xC4, 0x28, 0xC3
    };
    Put(dispatchAddress, dispatchCode);
    Put(dispatchAddress + 6, reinterpret_cast<Address>(host.pricingHook));
    DWORD oldProtect{};
    Require(VirtualProtect(reinterpret_cast<void*>(dispatchAddress), dispatchCode.size(),
                           PAGE_EXECUTE_READ, &oldProtect) &&
            FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(dispatchAddress),
                                  dispatchCode.size()), "make the pricing fixture caller executable");
    using PushFrameFn = void (*)(Address, Address, std::uint32_t);
    const auto dispatch = reinterpret_cast<PushFrameFn>(dispatchAddress);

    alignas(8) std::uint8_t vmStorage[0x98]{}, historyProgramStorage[0x100]{}, pricingProgramStorage[0x100]{};
    alignas(8) std::uint8_t frame[0x38]{};
    const auto vm = reinterpret_cast<Address>(vmStorage);
    const auto historyProgram = reinterpret_cast<Address>(historyProgramStorage);
    const auto pricingProgram = reinterpret_cast<Address>(pricingProgramStorage);
    const auto pricingFrame = reinterpret_cast<Address>(frame);
    const auto historyCode = reinterpret_cast<Address>(
        VirtualAlloc(nullptr, kHistoryProgramSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    const auto pricingCode = reinterpret_cast<Address>(
        VirtualAlloc(nullptr, kPricingProgramSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    Require(historyCode && pricingCode, "allocate verified script code fixtures");

    constexpr std::uint64_t previouslySoldModel = 0xAEBBE86DFF3FAC68ull;
    const std::array<std::uint64_t, 2> savedSale{kSoldModelKey, previouslySoldModel};
    std::array<std::uint64_t, 3> args{reinterpret_cast<Address>(savedSale.data()), savedSale[0], savedSale[1]};
    Put(vm + 0x10, std::uint8_t{1});
    Put(vm + 0x48, pricingFrame);
    Put(vm + 0x50, pricingFrame);
    Put(vm + 0x90, reinterpret_cast<Address>(args.data() + args.size()));
    Put(pricingFrame + 8, pricingProgram);
    Put(historyProgram + 0x10, kHistoryProgram);
    Put(historyProgram + 0xE8, historyCode);
    Put(historyProgram + 0xF8, kHistoryProgramSize);
    Put(pricingProgram + 0x10, std::uint32_t{0x08D17348});
    Put(pricingProgram + 0xE8, pricingCode);
    Put(pricingProgram + 0xF8, kPricingProgramSize);
    Put(historyCode + kHistoryProxy, kProxyBytes);
    Put(historyCode + kHistoryWrapper, kWrapperBytes);
    Put(historyCode + kHistoryLookup, kLookupBytes);
    Put(historyCode + kReturnFalse, kFalseBytes);

    const auto check = [&](std::uint32_t entry, std::uint32_t expected, const char* message) {
        const auto before = originalFrameCalls;
        dispatch(vm, historyProgram, entry);
        Require(originalFrameCalls == before + 1 && pricingEntry == expected, message);
    };
    for (const auto resume : kPricingResumes) {
        Put(pricingFrame, pricingCode + resume);
        Put(pricingCode + resume - kPricingHistoryCall.size(), kPricingHistoryCall);
        check(kHistoryProxy, kReturnFalse, "three pricing routes reach the real buyer's proxy");
        check(kHistoryWrapper, kReturnFalse, "three pricing routes support the direct history wrapper");
        check(kHistoryLookup, kReturnFalse, "map previews bypass the same discount on a direct history call");
        Require(args[1] == savedSale[0] && args[2] == savedSale[1] &&
                savedSale[0] == kSoldModelKey && savedSale[1] == previouslySoldModel,
                "existing model history and lookup arguments remain intact");
        check(0x20B0B, 0x20B0B, "the proxy history write remains original");
        check(0x48214, 0x48214, "the history store write remains original");
    }
    args[1] = 0x100;
    check(kHistoryProxy, kHistoryProxy, "other membership keys remain original");
    check(kHistoryLookup, kHistoryLookup, "direct history reads for other categories remain original");
    args[1] = kSoldModelKey;
    args[2] = 0;
    check(kHistoryProxy, kHistoryProxy, "missing model remains original");
    args[2] = previouslySoldModel;
    Put(pricingFrame, pricingCode + kPricingResumes.back() + 1);
    check(kHistoryProxy, kHistoryProxy, "other history users remain original");
    check(kHistoryLookup, kHistoryLookup, "unrelated direct history reads remain original");
    Put(pricingFrame, pricingCode + kPricingResumes.back());
    Put(historyCode + kHistoryProxy, std::uint8_t{0});
    check(kHistoryProxy, kHistoryProxy, "modified proxy uses the original calculation");
    Put(historyCode + kHistoryProxy, kProxyBytes);
    Put(historyCode + kHistoryLookup, std::uint8_t{0});
    check(kHistoryLookup, kHistoryLookup, "modified direct lookup uses the original calculation");
    Put(historyCode + kHistoryLookup, kLookupBytes);
    Put(historyCode + kReturnFalse, std::uint8_t{0});
    check(kHistoryProxy, kHistoryProxy, "modified fallback uses the original calculation");
    Put(historyCode + kReturnFalse, kFalseBytes);
    reinterpret_cast<PushFrameFn>(host.pricingHook)(vm, historyProgram, kHistoryProxy);
    Require(pricingEntry == kHistoryProxy, "other dispatcher return addresses remain original");
    host.tick(host.user, 0.016);
    host.tick(host.user, 0.016);
    Require(host.repeatSaleActivations == 1, "report the first pricing override once");
    VirtualFree(reinterpret_cast<void*>(historyCode), 0, MEM_RELEASE);
    VirtualFree(reinterpret_cast<void*>(pricingCode), 0, MEM_RELEASE);
}

void MakeType(Address program, Address records, uint32_t index) {
    const auto record = records + 0x88ull * index;
    Put(record + 0x1C, index);
    Put(record + 0x50, program);
}

void MakeBuyer(Address buyer, Address records, Address list, uint32_t key) {
    Put(buyer, (records + 0x88ull * 0x1667) | 0x4000000000000000ull);
    Put(buyer + 0x08, buyer + 0x200);
    Put(buyer + 0x18, 0x727D30ECu);
    Put(buyer + 0x30, key);
    Put(buyer + 0x60, 0xD1u);  // Includes separate cooldown and cached status bits.
    Put(buyer + 0x70, list);
    Put(buyer + 0x80, 30000u);
    Put(buyer + 0x84, 0u);
}

void RunPass(const Host& host) {
    for (int i = 0; i < 8; ++i) {
        host.tick(host.user, 0.016);
    }
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
    Require(argc == 4,
            "usage: offline-test.exe plugin.asi allocator-probe-or-empty packaged|defaults|wrapped|wrapped-alt|pricing-off");
    const auto module = LoadLibraryW(argv[1]);
    Require(module != nullptr, "Windows could not load the release ASI");
    // Import via FARPROC storage so MSVC can keep /W4 without an ABI cast warning.
    const auto initExport = GetProcAddress(module, "vise_plugin_init");
    const auto shutdownExport = GetProcAddress(module, "vise_plugin_shutdown");
    vise_plugin_entry_fn init{};
    vise_plugin_shutdown_fn shutdown{};
    std::memcpy(&init, &initExport, sizeof(init));
    std::memcpy(&shutdown, &shutdownExport, sizeof(shutdown));
    Require(init && shutdown, "VISE exports missing");

    const auto mode = std::wstring_view(argv[3]);
    const bool alternateImage = mode == L"wrapped-alt";
    const bool wrapped = mode == L"wrapped" || alternateImage;
    const bool packaged = mode == L"packaged" || wrapped || mode == L"pricing-off";
    const bool repeatPrice = mode == L"packaged" || wrapped;
    const bool supported = packaged;
    Host host;
    host.imageSize = alternateImage ? alternateImageSize : stockImageSize;
    host.supportsHooks = supported;
    host.image = reinterpret_cast<Address>(VirtualAlloc(nullptr, host.imageSize, MEM_RESERVE, PAGE_NOACCESS));
    Require(host.image != 0, "reserve synthetic image");
    if (supported) {
        PrepareNativeDispatch(host.image, wrapped);
        PreparePricingDispatch(host.image);
    }
    Require(VirtualAlloc(reinterpret_cast<void*>(host.image + 0x7CD000), 0x1000, MEM_COMMIT, PAGE_READWRITE) != nullptr,
            "commit allocator code page");
    Require(VirtualAlloc(reinterpret_cast<void*>(host.image + 0xABCE000), 0x1000, MEM_COMMIT, PAGE_READWRITE) != nullptr,
            "commit heap globals page");
    unsigned char probe[sizeof(stockAllocatorProbe)]{};
    if (*argv[2]) {
        const auto file = CreateFileW(argv[2], GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        Require(file != INVALID_HANDLE_VALUE, "open verified allocator bytes");
        DWORD bytes = 0;
        Require(ReadFile(file, probe, sizeof(probe), &bytes, nullptr) && bytes == sizeof(probe), "read allocator bytes");
        CloseHandle(file);
    } else {
        std::memcpy(probe, stockAllocatorProbe, sizeof(probe));
    }
    std::memcpy(reinterpret_cast<void*>(host.image + 0x7CD4B0), probe, sizeof(probe));

    const auto heap = reinterpret_cast<Address>(VirtualAlloc(nullptr, 2 * 1024 * 1024,
                                                              MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    Require(heap != 0, "allocate script heap fixture");
    Put(host.image + 0xABCE178, heap);
    Put(host.image + 0xABCE1E8, heap + 0x40000);  // Both spaces report this allocation.
    const auto buyer = heap + 0x7FFD0;             // Object crosses the scan chunk boundary.
    const auto otherBuyer = heap + 0x81000;
    const auto randy = heap + 0x81100;
    const auto unavailableMoses = heap + 0x81200;
    const auto saleList = heap + 0x90000;
    const auto sales = heap + 0x90100;
    const auto badSaleList = heap + 0x90200;
    const auto badSales = heap + 0x90300;
    const auto badTierBuyer = heap + 0x82000;
    const auto list = heap + 0x83000;
    const auto tiers = heap + 0x84000;
    const auto tier = heap + 0x85000;
    const auto badList = heap + 0x86000;
    const auto badTiers = heap + 0x87000;
    const auto badTier = heap + 0x88000;
    const auto program = heap + 0x1000;
    const auto records = heap + 0x100000;
    const auto sharedProgram = heap + 0x2000;
    const auto sharedRecords = reinterpret_cast<Address>(
        VirtualAlloc(nullptr, 0x400000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    Require(sharedRecords != 0, "allocate shared script types");
    Put(sharedProgram + 0x10, 0x08D17348u);
    Put(sharedProgram + 0x30, sharedRecords);
    MakeType(sharedProgram, sharedRecords, 0x68C5);
    MakeType(sharedProgram, sharedRecords, 0x657E);

    Put(program + 0x10, 0x0E8E47D1u);
    Put(program + 0x30, records);
    MakeType(program, records, 0x1667);
    MakeType(program, records, 0x12A9);
    MakeType(program, records, 0x0ECA);
    for (const bool wrong : {false, true}) {
        const auto rowList = wrong ? badList : list;
        const auto rowArray = wrong ? badTiers : tiers;
        const auto rowTier = wrong ? badTier : tier;
        Put(rowList, records + 0x88ull * 0x12A9);
        Put(rowList + 0x08, rowArray);
        Put(rowList + 0x10, 1u);
        Put(rowArray + 0x08, 4u);
        Put(rowArray + 0x10, 8u);
        Put(rowArray + 0x28, rowTier);
        Put(rowTier, records + 0x88ull * 0x0ECA);
        Put(rowTier + 0x08, 1u);
        Put(rowTier + 0x0C, 0x9DEA54FBu);
        Put(rowTier + 0x10, wrong ? 0x8B79220Fu : 0x8B79220Eu);
        Put(rowTier + 0x18, 15000u);
        Put(rowTier + 0x1C, 0x7FFFFFFFu);
    }
    MakeBuyer(buyer, records, list, 0x12D4E021);
    MakeBuyer(otherBuyer, records, list, 0x9D86D5EB);
    Put(otherBuyer + 0x18, 0xC43A13C2u);
    Put(otherBuyer + 0x60, 0xF0u);
    Put(otherBuyer + 0x8C, saleTime);
    MakeBuyer(randy, records, list, 0x7915DFDF);
    Put(randy + 0x18, 0xC71DBE0Eu);
    Put(randy + 0x8C, saleTime);
    MakeBuyer(unavailableMoses, records, list, 0x9D86D5EB);
    Put(unavailableMoses + 0x18, 0xC43A13C2u);
    Put(unavailableMoses + 0x60, 0xF1u);
    Put(unavailableMoses + 0x8C, saleTime);

    for (const bool wrong : {false, true}) {
        const auto locations = wrong ? badSales : sales;
        const auto locationsList = wrong ? badSaleList : saleList;
        Put(locationsList, sharedRecords + 0x88ull * 0x68C5);
        Put(locationsList + 0x08, locations);
        Put(locationsList + 0x10, 5u);
        Put(locationsList + 0x14, 7u);
        Put(locations + 0x08, 8u);
        Put(locations + 0x10, 8u);
        Put(locations + 0x20, sharedRecords + 0x88ull * (wrong ? 0x68C5 : 0x657E));
        Put(locations + 0x28, waxmanIsland);
        Put(locations + 0x2C, saleTime);
        Put(locations + 0x30, downtown);
        Put(locations + 0x34, saleTime - 1);
        Put(locations + 0x38, unrelatedShop);
        Put(locations + 0x3C, saleTime);
        Put(locations + 0x40, waxmanIsland);
        Put(locations + 0x44, expiredTime - 1);
        Put(locations + 0x48, downtown);
        Put(locations + 0x4C, currentTime + 1);
        Put(locations + 0x50, downtown);
        Put(locations + 0x54, saleTime);  // Unused array capacity.
    }
    MakeBuyer(badTierBuyer, records, badList, 0x12D4E021);

    vise_host_api_v1 api{};
    api.size = offsetof(vise_host_api_v1, target_image) + sizeof(api.target_image);
    api.abi_major = VISE_ABI_MAJOR;
    api.abi_minor = 2;
    api.ctx = &host;
    api.log = Log;
    api.register_tick = Register;
    api.unregister_tick = Unregister;
    api.target_image = Target;
    api.query_capability = Query;
    api.invoke_native = Invoke;
    if (supported) {
        api.size = offsetof(vise_host_api_v1, register_hook) + sizeof(api.register_hook);
        api.abi_minor = 6;
        api.register_hook = RegisterHook;
    }

    vise_plugin_info_v1 info{};
    --host.stamp;
    Require(init(&api, &info) == VISE_ERR_NOT_SUPPORTED && !host.tick, "incorrect build refusal");
    ++host.stamp;
    const auto reportedImageSize = host.imageSize;
    host.imageSize = minimumImageSize - 1;
    Require(init(&api, &info) == VISE_ERR_NOT_SUPPORTED && !host.tick, "truncated heap pointer refusal");
    host.imageSize = reportedImageSize;
    Put(host.image + 0x7CD4B0, static_cast<unsigned char>(probe[0] ^ 1));
    Require(init(&api, &info) == VISE_ERR_NOT_SUPPORTED && !host.tick, "incorrect allocator refusal");
    Put(host.image + 0x7CD4B0, probe[0]);
    Require(init(&api, &info) == VISE_OK && host.tick, "valid image initializes regardless of launcher padding");
    Require(info.abi_minor == 2, "plugin advertises the minimum ABI it uses");
    Require(host.sawSettings && host.readAutomation == packaged && host.readCooldown == packaged &&
            host.readNearbyTheft == packaged && host.readRepeatSale == repeatPrice,
            "INI settings loaded adjacent to the ASI");

    RunPass(host);
    Require(Get<uint32_t>(buyer + 0x60) == 0xD1 &&
            Get<uint32_t>(sales + 0x2C) == saleTime &&
            Get<uint32_t>(otherBuyer + 0x8C) == saleTime, "no writes before script ticks");
    host.scriptTick = true;
    host.nativeResultSlots = 0;
    RunPass(host);
    Require(Get<uint32_t>(buyer + 0x60) == 0xD1 &&
            Get<uint32_t>(sales + 0x2C) == saleTime, "no writes when the thread ID result is empty");
    host.nativeResultSlots = VISE_NATIVE_MAX_RETURNS;
    host.returnClock = false;
    RunPass(host);
    Require(Get<uint32_t>(sales + 0x2C) == saleTime && Get<uint32_t>(otherBuyer + 0x8C) == saleTime,
            "unavailable game clock leaves the cooldown in place");
    host.returnClock = true;
    Sleep(425);
    RunPass(host);
    Require(Get<uint32_t>(buyer + 0x60) == 0xC1, "clear only Pay 'n' Spray quota bit");
    Require(Get<uint32_t>(buyer + 0x80) == 30000 && Get<uint32_t>(buyer + 0x84) == 0, "sale totals preserved");
    Require(Get<uint32_t>(tier + 0x18) == 15000, "quota configuration and prices untouched");
    Require(Get<uint32_t>(otherBuyer + 0x60) == 0xF0, "Moses buyer flags and daily cap untouched");
    Require(Get<uint32_t>(otherBuyer + 0x8C) == (packaged ? expiredTime : saleTime), "Moses sale timer only");
    Require(Get<uint32_t>(randy + 0x8C) == saleTime && Get<uint32_t>(unavailableMoses + 0x8C) == saleTime,
            "Randy and an independently unavailable buyer remain untouched");
    Require(Get<uint32_t>(sales + 0x2C) == (packaged ? expiredTime : saleTime) &&
            Get<uint32_t>(sales + 0x34) == (packaged ? expiredTime : saleTime - 1),
            "expire the sale timers at both verified Pay 'n' Spray locations");
    Require(Get<uint32_t>(sales + 0x3C) == saleTime &&
            Get<uint32_t>(sales + 0x44) == expiredTime - 1 &&
            Get<uint32_t>(sales + 0x4C) == currentTime + 1 &&
            Get<uint32_t>(sales + 0x54) == saleTime &&
            Get<uint32_t>(badSales + 0x2C) == saleTime,
            "unrelated, elapsed, future, unused, and unexpected entries remain untouched");
    Require(Get<uint32_t>(saleList + 0x10) == 5 && Get<uint32_t>(saleList + 0x14) == 7 &&
            Get<uint32_t>(sales + 0x28) == waxmanIsland &&
            host.cooldownActivations == (packaged ? 2u : 0u),
            "retain the sale queue and report both cooldown paths once");
    Require(Get<uint32_t>(badTierBuyer + 0x60) == 0xD1, "unknown tier untouched");
    Require(host.activations == 1, "activation logged once");

    const auto reloadedBuyer = heap + 0x96000;
    MakeBuyer(reloadedBuyer, records, list, 0x12D4E021);
    if (supported) {
        Require(host.decoratorHook && !host.hookRefused, "the packaged setting registers the hook");
        CheckNearbyTheft(host);
    } else {
        Require(!host.decoratorHook, "the default setting leaves the hook inactive");
    }
    if (repeatPrice) {
        Require(host.pricingHook && !host.repeatSaleRefused, "the packaged pricing option registers its hook");
        CheckRepeatSalePricing(host);
    } else {
        Require(!host.pricingHook, "the pricing hook stays off without its toggle");
    }

    host.nativeResultSlots = 1;
    Put(sales + 0x2C, saleTime);
    Sleep(2100);
    RunPass(host);
    Require(Get<uint32_t>(sales + 0x2C) == (packaged ? expiredTime : saleTime) &&
            host.cooldownActivations == (packaged ? 2u : 0u),
            "a second sale at the same shop expires independently");
    Require(Get<uint32_t>(reloadedBuyer + 0x60) == 0xC1 && host.activations == 1, "recreated buyer supported");
    shutdown(&api);
    Require(!host.tick, "tick unregisters at shutdown");
    if (supported) {
        // An older host still loads the baseline features when the new option is on.
        api.abi_minor = 2;
        api.size = offsetof(vise_host_api_v1, target_image) + sizeof(api.target_image);
        host.decoratorHook = nullptr;
        host.pricingHook = nullptr;
        Require(init(&api, &info) == VISE_OK && host.hookRefused && !host.decoratorHook,
                "an older host skips the new hook and still initializes");
        Require(host.repeatSaleRefused == repeatPrice && !host.pricingHook,
                "an older host skips unsupported pricing and leaves other features available");
        shutdown(&api);
    }

    FreeLibrary(module);
    VirtualFree(reinterpret_cast<void*>(sharedRecords), 0, MEM_RELEASE);
    VirtualFree(reinterpret_cast<void*>(heap), 0, MEM_RELEASE);
    VirtualFree(reinterpret_cast<void*>(host.image), 0, MEM_RELEASE);
    std::printf("PASS: VISE lifecycle, image guards, quota, cooldown, nearby theft, and pricing at image size 0x%llX.\n",
                static_cast<unsigned long long>(reportedImageSize));
}
