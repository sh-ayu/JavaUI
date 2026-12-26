// Game types and virtual slots used by JavaUI on Minecraft Bedrock 1.26.71.1 arm64-v8a.
//
// Slots are Itanium vtable indexes (two destructor entries first), matched against LeviLamina's 26.60 headers and
// checked in libminecraftpe.so; verifyLayout() compares the ones that also have a signature before any is used.
// Struct layouts follow BedrockTools (MIT, Copyright (c) 2026 RadiantByte). See THIRD_PARTY_NOTICES.md.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace javaui::android::abi {

static_assert(sizeof(void*) == 8 && sizeof(std::string) == 24, "libc++ arm64 only");

struct Area { // RectangleArea
    float x0, x1, y0, y1;
};
struct Color {
    float r, g, b, a;
};
struct Vec2 {
    float x, y;
};
struct TextMeasure {
    float fontSize, linePadding;
    bool  shadow, showColorSymbol, hideHyphen;
    int   alignment;
};
struct Caret {
    int  position;
    bool visible;
};
enum TextAlign : int { Left = 0, Right = 1, Center = 2 };
struct Font;
struct ClientTexture;

enum class FileSystem : int { UserPackage = 0, Raw = 2 };

// HashedString / ResourceLocation hash: FNV-1 (multiply, then xor), 64 bit.
constexpr std::uint64_t hash(std::string_view s) noexcept {
    if (s.empty()) return 0;
    std::uint64_t h = 0xCBF29CE484222325ull;
    for (char const c : s) h = (h * 0x100000001B3ull) ^ static_cast<unsigned char>(c);
    return h;
}

struct ResourceLocation {
    FileSystem    fileSystem;
    std::string   path;
    std::uint64_t pathHash;
    std::uint64_t fullHash;
    ResourceLocation(std::string p, FileSystem fs)
    : fileSystem(fs), path(std::move(p)), pathHash(hash(path)), fullHash(pathHash ^ static_cast<std::uint64_t>(fs)) {}
};
static_assert(sizeof(ResourceLocation) == 48 && offsetof(ResourceLocation, path) == 8);

struct HashedString {
    std::uint64_t              hashValue;
    std::string                str;
    mutable HashedString const* lastMatch = nullptr;
    explicit HashedString(char const* s) : hashValue(hash(s)), str(s) {}
};
static_assert(sizeof(HashedString) == 40);

// mce::TexturePtr; the texture data starts with its ClientTexture.
struct TexturePtr {
    std::shared_ptr<void const>       data;
    std::shared_ptr<ResourceLocation> location;
};

// Bedrock::NonOwnerPointer: the control block starts with "the object is alive".
template <class T>
struct NonOwnerPointer {
    std::shared_ptr<bool const> alive;
    T*                          object = nullptr;
    T* get() const noexcept { return alive && *alive ? object : nullptr; }
};
static_assert(sizeof(NonOwnerPointer<void>) == 24);

// FontHandle: vptr, control block, NonOwnerPointer<FontRepository>, shared_ptr<Font> at 0x30, id, dummy flag.
struct alignas(8) FontHandleStorage {
    std::byte bytes[0x50];
};
inline constexpr std::size_t kFontHandleFont = 0x30;

namespace client { // ClientInstance vtable
inline constexpr std::size_t Update               = 11; // bool update(bool, bool)
inline constexpr std::size_t RequestLeaveGame     = 7;  // void requestLeaveGame(bool switchScreen, bool sync)
inline constexpr std::size_t GetLocalPlayer       = 14;
inline constexpr std::size_t Quit                 = 57; // void quit(std::string const&, std::string const&)
inline constexpr std::size_t GetMinecraftGame     = 58;
inline constexpr std::size_t GetFontHandle        = 67; // FontHandle (sret)
inline constexpr std::size_t GetUnicodeFontHandle = 69;
inline constexpr std::size_t GetGuiScale          = 186; // 185 is getDeferredLighting
inline constexpr std::size_t GetCurrentSceneStack = 212; // NonOwnerPointer<ISceneStack> (sret)
inline constexpr std::size_t GetCurrentUIRouter   = 213; // OreUI::Router&
inline constexpr std::size_t PlayUI               = 291; // void playUI(std::string const&, float, float)
inline constexpr std::size_t ConnectToServer      = 406; // void connectToThirdPartyServer(std::string const&, int)
} // namespace client

namespace stack { // SceneStack vtable
inline constexpr std::size_t SchedulePopScreen       = 27; // void schedulePopScreen(int)
inline constexpr std::size_t GetSize                 = 39;
inline constexpr std::size_t GetScreenName           = 45; // std::string (sret), of the screen on top
inline constexpr std::size_t GetLastPoppedScreenName = 47; // std::string const&
inline constexpr std::size_t GetScheduledPopCount    = 59; // int
// First instruction of the two short getters, compared before the stack is used.
inline constexpr std::uint32_t kGetSizeCode              = 0xB9809000; // ldrsw x0, [x0, #0x90]
inline constexpr std::uint32_t kGetScheduledPopCountCode = 0xB9409800; // ldr w0, [x0, #0x98]
} // namespace stack

namespace context { // MinecraftUIRenderContext vtable
inline constexpr std::size_t GetLineLength            = 2;
inline constexpr std::size_t GetTextAlpha             = 3;
inline constexpr std::size_t SetTextAlpha             = 4;
inline constexpr std::size_t DrawTextView             = 7; // the std::string_view overload
inline constexpr std::size_t FlushText                = 8;
inline constexpr std::size_t DrawImage                = 9;
inline constexpr std::size_t FlushImages              = 11;
inline constexpr std::size_t FillRectangle            = 17;
inline constexpr std::size_t SetClippingRectangle     = 24;
inline constexpr std::size_t SetFullClippingRectangle = 25;
inline constexpr std::size_t SaveClippingRectangle    = 26;
inline constexpr std::size_t RestoreClippingRectangle = 27;
inline constexpr std::size_t GetFullClippingRectangle = 28;
inline constexpr std::size_t Finish                   = 31; // cleanup()
inline constexpr std::size_t GetTexture               = 33;

inline constexpr std::size_t kClient    = 0x8;   // IClientInstance&
inline constexpr std::size_t kScreen    = 0x10;  // ScreenContext&
inline constexpr std::size_t kDebugFont = 0x100; // mDebugTextFontHandle (0xD0) + kFontHandleFont
} // namespace context

// ScreenContext -> Camera -> worldMatrixStack: a std::deque<Matrix> with 64 matrices of 64 bytes per block.
namespace matrix {
inline constexpr std::size_t kCamera = 0x18; // in ScreenContext
inline constexpr std::size_t kBlocks = 0x50, kStart = 0x68, kSize = 0x70, kDirty = 0x88; // in Camera
inline constexpr std::size_t kPerBlock = 64;
} // namespace matrix

namespace level { // Level vtable
inline constexpr std::size_t GetPlayerList       = 320; // unordered_map<mce::UUID, PlayerListEntry> const&
inline constexpr std::size_t GetRuntimeActorList = 326;
inline constexpr std::size_t TryGetScoreboard    = 365;
} // namespace level

namespace i18n { // I18n vtable
inline constexpr std::size_t Get = 18; // string get(string const&, shared_ptr<Localization const>)
} // namespace i18n

namespace hover { // HoverTextRenderer
inline constexpr std::size_t kContent = 0x10, kFormatted = 0x28, kCursor = 0x40;
} // namespace hover

namespace view { // ScreenView (no vtable)
// ScreenView::getScreenName (0x9274018) reads the name through exactly this chain.
inline constexpr std::size_t kController  = 0x40; // shared_ptr<ScreenController>
inline constexpr std::size_t kVisualTree  = 0x50; // unique_ptr<VisualTree>
inline constexpr std::size_t kTreeRoot    = 0x08; // VisualTree::mRootControl
inline constexpr std::size_t kControlName = 0x20; // UIControl::mName
} // namespace view

template <class T>
T& field(void* object, std::size_t offset) noexcept {
    return *reinterpret_cast<T*>(static_cast<std::byte*>(object) + offset);
}

inline std::uintptr_t slotAddress(void* object, std::size_t slot) noexcept {
    return (*reinterpret_cast<std::uintptr_t* const*>(object))[slot];
}

// Calls virtual function `slot` with signature Ret(Args...).
template <class Ret, class... Args>
Ret vcall(void* object, std::size_t slot, Args... args) {
    return reinterpret_cast<Ret (*)(void*, Args...)>(slotAddress(object, slot))(object, args...);
}

} // namespace javaui::android::abi
