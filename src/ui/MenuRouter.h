#pragma once

#include "core/JavaUIConfig.h"
#include "core/RakNetPinger.h"
#include "core/ResourcePacks.h"
#include "core/PriorityProfiles.h"
#include "core/SettingsModel.h"
#include "core/TextEdit.h"
#include "core/WorldCreation.h"
#include "core/WorldScanner.h"
#include "ui/IRenderer.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace javaui::ui {

enum class MenuScreenId {
    None,
    Title,
    Worlds,
    Servers,
    DirectConnect,
    AddServer,
    Pause,
    OptionsHub,
    OptionsCategory,
    Loading,
    Disconnect,
    Death,
    CreateWorld,
    FlatCustomize, // Java CreateFlatWorldScreen (from Create New World > World > Customize)
    FlatPresets,   // Java PresetFlatWorldScreen (from FlatCustomize > Presets)
    ResourcePacks, // Java PackSelectionScreen (from Options > Resource Packs...), editing Bedrock's global packs
    GameRules,     // Java EditGameRulesScreen (from Create New World > More > Game Rules)
    DataPacks,     // Java PackSelectionScreen for data packs (Create New World > More > Data Packs): behavior packs
};

// Bedrock may briefly return to start_screen before the failed join finishes saving.
constexpr bool keepJoinResult(MenuScreenId screen, bool cleanupPending) noexcept {
    return cleanupPending && (screen == MenuScreenId::Disconnect || screen == MenuScreenId::Servers);
}

// The same teardown a few seconds late, after the player has moved on: whatever menu is open stays.
constexpr bool keepMenuDuringLateTeardown(MenuScreenId screen) noexcept {
    return screen != MenuScreenId::None && screen != MenuScreenId::Loading && screen != MenuScreenId::Pause
        && screen != MenuScreenId::Death;
}

enum class LoadingContextKind {
    World,
    Server,
    Saving,
};

// Java 1.20.5+ LevelLoadingScreen / ConnectScreen draw the translucent menu background over the panorama, so the
// modern style draws them translucent (Bedrock's progress panel is hidden instead of painted over). The classic
// style keeps the opaque dirt; "Saving world" stays opaque because it also covers the post-exit transition.
bool loadingScreenIsTranslucent(UiStyle style, LoadingContextKind kind) noexcept;

struct LiveMenuContext {
    bool               inWorld         = false;
    bool               isMultiplayer   = false;
    bool               isLocalServer   = false; // Java Minecraft#isLocalServer(): this process hosts the world
    LoadingContextKind loadingKind     = LoadingContextKind::World;
    float              loadingProgress = -1.0f; // < 0: indeterminate; [0..1]: monotonic session progress
    // Local world start before Bedrock's world-loading screen appears: Java shows GenericMessageScreen
    // "Preparing Resources..." (WorldOpenFlows) before LevelLoadingScreen.
    bool               loadingPreparing = false;
    bool               loadingCancelled = false; // Saving after a cancelled server join: no world is being saved
    uint32_t           loadingSeed     = 1u;
    std::string        loadingTitle;
    std::string        loadingMessage;
    std::string        topScreenName;
    std::string        worldOrServerName;
    std::string        disconnectTitle;
    std::string        disconnectBody;
    bool               deathHardcore   = false;
    double             deathElapsedSec = 0.0; // time since the death screen opened (Java: buttons after 1s)
    std::string        versionLabel = "Minecraft 1.26.60 (JavaUI 1.1.1)";
    // Bedrock's own square 24x24 settings icons from its installed new UI (data/gui/dist/hbui/assets), as UTF-8
    // file paths; empty when not found (JavaUI's pixel drawings are used then).
    std::string        languageIconPath;
    std::string        accessibilityIconPath;
    // Resource pack changes made in a world take effect right away (PackPriorityOverride's reload is available);
    // otherwise they apply after the world is left.
    bool               packLiveReload = false;
};

// A page of Bedrock's own settings screen. Its OreUI routes are "/oreui-settings/<tab>" (hbui index.js: the side
// menu opens a tab with replace(`/oreui-settings/${tab}`)); Default is the entry Bedrock's own Settings button uses.
enum class VanillaSettingsPage {
    Default,       // Options screen "Vanilla Settings..."
    Language,      // title screen language icon
    Accessibility, // title screen accessibility icon
};

struct MenuCallbacks {
    std::function<void(LocalWorldEntry const&)>              onLaunchWorld;
    std::function<void(SavedServer const&)>                  onConnectServer;
    std::function<void()>                                    onResumeGame;
    std::function<void()>                                    onLeaveWorld;
    std::function<void()>                                    onQuitGame;
    std::function<void()>                                    onOpenVanillaUi;
    std::function<void()>                                    onOpenVanillaCreateWorld;
    std::function<void(VanillaSettingsPage)>                onOpenVanillaSettings;
    std::function<void()>                                    onRefreshWorlds;
    std::function<void()>                                    onRefreshServers;
    std::function<void(GameSettingItem const&)>              onApplySetting;
    std::function<void()>                                    onConfigChanged;
    std::function<void()>                                    onPlayClick; // Java button click sound
    std::function<void()>                                    onRespawn;   // death screen: Respawn / Spectate World
    std::function<void(NewWorldOptions const&)>              onCreateWorld;
    std::function<void(LocalWorldEntry const&)>              onEditWorld;   // Bedrock's world settings screen
    std::function<void(LocalWorldEntry const&)>              onDeleteWorld; // after Java's delete ConfirmScreen
    std::function<std::string()>                             getClipboard; // text boxes: Ctrl+V
    std::function<void(std::string const&)>                  setClipboard; // text boxes: Ctrl+C / Ctrl+X
    // Resource pack screen: collect the packs (answered later through MenuRouter::setPackLists), apply the
    // new global pack list (top = highest priority), and open the resource pack folder.
    std::function<void(PriorityProfiles)> onSavePriority;
    std::function<void()> onPriorityFolder;
    std::function<void()>                                    onRequestPacks;
    std::function<void(std::vector<PackInfo> const&)>        onApplyPacks;
    std::function<void()>                                    onOpenPackFolder;
    // Create New World > More: Bedrock's default game rules (answered through setGameRuleDefaults), the behavior
    // packs for the Data Packs screen (answered through setPackLists) and their folder.
    std::function<void()>                                    onRequestGameRules;
    std::function<void()>                                    onRequestDataPacks;
    std::function<void()>                                    onOpenDataPackFolder;
    // Java ConnectScreen "Cancel": stop joining the server and go back to the server list.
    std::function<void()>                                    onCancelJoin;
};

struct PointerInput {
    float x = -1.0f;
    float y = -1.0f;
};

class MenuRouter {
public:
    MenuRouter(JavaUIConfig& config, RakNetPinger& pinger, MenuCallbacks callbacks);

    MenuScreenId currentScreen() const noexcept { return mScreen; }
    void showCreateBusy(double nowSec) noexcept {
        mCreateBusyUntil = nowSec + 3.0;
        mCreateSentUntil = 0.0; // refused: may be tried again
        if (mScreen == MenuScreenId::Loading) mScreen = MenuScreenId::CreateWorld;
    }
    bool         isOpen() const noexcept { return mScreen != MenuScreenId::None; }
    bool         isVanillaBypass() const noexcept { return mVanillaBypass; }

    void setVanillaBypass(bool bypass) noexcept;
    // After a temporary trip into a Bedrock screen (Create New World / Edit World / settings), reopen the JavaUI
    // screen it was entered from. False when there is none to return to (the caller then shows the title).
    bool restoreScreenAfterBypass() noexcept;
    void openScreen(MenuScreenId id);
    void closeOverlay() noexcept;
    void resetReturnToTitle() noexcept { mReturnScreen = MenuScreenId::Title; }
    void setResumePending(bool pending) noexcept { mResumePending = pending; }
    bool isResumePending() const noexcept { return mResumePending; }

    void setWorlds(std::vector<LocalWorldEntry> worlds);
    void setSettings(std::vector<GameSettingItem> settings);
    // The packs the resource pack screen lists (from the game thread). Ignored unless that screen waits for them.
    void setPackLists(PackSelection lists, PriorityProfiles profiles = {});
    // Bedrock's default game rules (from a fresh LevelSettings, game thread). Ignored unless the Edit Game Rules
    // screen waits for them; an empty list means they could not be read.
    void setGameRuleDefaults(std::vector<GameRuleValue> rules);
    void syncJavaUISettingsFromConfig();

    // Launches suppression guard so vanilla start_screen doesn't flash during world/server load.
    void beginLaunchTransition(double nowSec, double durationSec = 2.5) noexcept;
    bool isLaunchTransitionActive(double nowSec) const noexcept;
    void clearLaunchTransition() noexcept { mLaunchTransitionUntilSec = 0.0; }

    // Input & rendering
    void render(IRenderer& r, float screenW, float screenH, PointerInput ptr, LiveMenuContext const& ctx, double nowSec);
    bool onMouseDown(float x, float y, int button, double nowSec, LiveMenuContext const& ctx);
    bool onMouseMove(float x, float y, LiveMenuContext const& ctx);
    bool onMouseUp(float x, float y, int button);
    bool onMouseWheel(float delta);
    bool onKeyDown(int vkCode, bool ctrlDown, double nowSec, LiveMenuContext const& ctx, bool shiftDown = false);
    bool onCharInput(char ch);
    // Committed UTF-8 text from an input method (Android). Control characters are dropped.
    bool onTextInput(std::string_view utf8);

    // Touch screens (Android): a tap that misses every control goes to the nearest button within reach, and
    // hints about keyboard shortcuts are hidden. Off by default (mouse behaviour is unchanged).
    void setTouchMode(bool enabled) noexcept { mTouchMode = enabled; }
    bool isTouchMode() const noexcept { return mTouchMode; }
    // The focused text box at the last render (to raise the soft keyboard and keep the box above it).
    std::optional<Rect> focusedFieldRect() const noexcept;

private:
    struct ButtonHit {
        Rect                  rect;
        std::function<void()> onClick;
        bool                  enabled = true;
    };

    struct SliderHit {
        Rect   rect;
        size_t settingIndex = 0;
    };

    struct EditHit {
        Rect rect;
        int  fieldId = 0;
    };

    // Screen renderers (split into dedicated .cpp files to avoid a monolithic file)
    void renderTitle(IRenderer& r, float w, float h, PointerInput ptr, LiveMenuContext const& ctx, double nowSec);
    void renderWorlds(IRenderer& r, float w, float h, PointerInput ptr, LiveMenuContext const& ctx, double nowSec);
    void renderServers(IRenderer& r, float w, float h, PointerInput ptr, LiveMenuContext const& ctx, double nowSec);
    void renderServerSubForm(IRenderer& r, float w, float h, PointerInput ptr, bool isDirectConnect, double nowSec);
    void renderPause(IRenderer& r, float w, float h, PointerInput ptr, LiveMenuContext const& ctx, double nowSec);
    void renderOptionsHub(IRenderer& r, float w, float h, PointerInput ptr, LiveMenuContext const& ctx, double nowSec);
    void renderOptionsCategory(IRenderer& r, float w, float h, PointerInput ptr, LiveMenuContext const& ctx, double nowSec);
    void renderLoading(IRenderer& r, float w, float h, PointerInput ptr, LiveMenuContext const& ctx, double nowSec);
    void renderDisconnect(IRenderer& r, float w, float h, PointerInput ptr, LiveMenuContext const& ctx, double nowSec);
    void renderDeath(IRenderer& r, float w, float h, PointerInput ptr, LiveMenuContext const& ctx, double nowSec);
    void renderDeathConfirm(IRenderer& r, float w, float h, PointerInput ptr, double nowSec);
    void renderCreateWorld(IRenderer& r, float w, float h, PointerInput ptr, double nowSec);
    void renderFlatCustomize(IRenderer& r, float w, float h, PointerInput ptr);
    void renderFlatPresets(IRenderer& r, float w, float h, PointerInput ptr, double nowSec);
    void openFlatCustomize(); // from the World tab, editing a copy of mNewWorld.flat
    void openFlatPresets();
    void renderResourcePacks(IRenderer& r, float w, float h, PointerInput ptr, LiveMenuContext const& ctx, double nowSec);
    void resetPackScreen(MenuScreenId id); // empty lists, waiting for setPackLists
    void openResourcePacks();
    void closeResourcePacks(); // Java PackSelectionScreen#onClose: commit, then back to the options screen
    void openDataPacks();      // from Create New World > More; the chosen packs stay in mNewWorld.dataPacks
    void closeDataPacks();     // Done / Esc: keep the selection, back to Create New World
    void renderGameRules(IRenderer& r, float w, float h, PointerInput ptr, double nowSec);
    void openGameRules();
    void closeGameRules(bool apply); // Done (apply) / Cancel or Esc (discard), back to Create New World
    bool onPackRowClick(float x, float y);

    ButtonHit const* nearestButton(float x, float y) const noexcept;
    void addButton(IRenderer& r, Rect const& rect, std::string_view label, PointerInput ptr, std::function<void()> onClick, bool enabled = true);
    void applySliderAtX(size_t settingIdx, Rect const& rect, float mouseX);
    void applyJavaUISettingToConfig(GameSettingItem const& item);
    bool submitServerForm(bool isDirectConnect); // false when the address does not parse

    JavaUIConfig&                mConfig;
    RakNetPinger&                mPinger;
    MenuCallbacks                mCallbacks;

    MenuScreenId                 mScreen           = MenuScreenId::None;
    MenuScreenId                 mHitScreen        = MenuScreenId::None;
    MenuScreenId                 mReturnScreen     = MenuScreenId::Title;
    bool                         mVanillaBypass    = false;
    MenuScreenId                 mScreenBeforeBypass = MenuScreenId::None;
    bool                         mResumePending    = false;
    bool                         mTouchMode        = false;
    double                       mLaunchTransitionUntilSec = 0.0;

    // Java DeathScreen.TitleConfirmScreen ("Are you sure you want to quit?") over the death screen.
    bool                         mDeathConfirm         = false;
    double                       mDeathConfirmOpenedSec = 0.0;

    // Java SelectWorldScreen delete ConfirmScreen over the world list (the world it asks about).
    std::optional<LocalWorldEntry> mWorldDeleteConfirm;
    std::optional<SavedServer>     mServerDeleteConfirm; // Java ConfirmScreen over the server list
    void renderWorldDeleteConfirm(IRenderer& r, float w, float h, PointerInput ptr);
    void renderServerDeleteConfirm(IRenderer& r, float w, float h, PointerInput ptr);
    void renderDeleteConfirm(
        IRenderer&            r,
        float                 w,
        float                 h,
        PointerInput          ptr,
        std::string_view      keyPrefix,
        std::string const&    name,
        std::function<void()> onDelete,
        std::function<void()> onCancel
    );

    // Worlds state
    std::vector<LocalWorldEntry> mWorlds;
    int                          mSelectedWorldIdx = -1;
    std::string                  mWorldSearch;
    float                        mWorldScroll      = 0.0f;
    double                       mLastWorldClickSec = -10.0;
    int                          mLastWorldClickIdx = -1;

    // Servers state
    int                          mSelectedServerIdx  = -1;
    float                        mServerScroll       = 0.0f;
    double                       mLastServerClickSec = -10.0;
    int                          mLastServerClickIdx = -1;
    std::string                  mFormName;
    std::string                  mFormAddress;
    std::optional<SavedServer>   mLastConnectedServer;
    int                          mEditServerIdx = -1; // >= 0 while the Edit Server Info form edits an entry

    // Options state
    std::vector<GameSettingItem> mSettings;
    std::string                  mActiveOptionsCategory = "Video";
    float                        mOptionsScroll         = 0.0f;
    std::optional<SliderHit>     mDraggingSlider;

    // Create New World state (tab 0 Game, 1 World, 2 More)
    double                       mCreateBusyUntil = 0.0;
    double                       mCreateSentUntil = 0.0; // one request per press, however fast the clicks come
    int                          mCreateTab = 0;
    NewWorldOptions              mNewWorld;

    // Superflat screens: the layers being edited (applied to mNewWorld.flat only by Done), the selected layer in
    // display order (top first; -1 none), and the preset screen's list selection and share text.
    FlatWorldSettings            mFlatEdit;
    int                          mFlatSelected   = -1;
    float                        mFlatScroll     = 0.0f;
    int                          mPresetSelected = -1;
    float                        mPresetScroll   = 0.0f;
    std::string                  mPresetText;

    // Resource pack screen: the lists being edited, the active packs when it opened (to apply only a change),
    // whether the game thread has answered yet, the search text, per-list scroll and the clicked row.
    struct PackRowHit {
        Rect row;
        Rect icon;
        int  list = 0; // 0 = available, 1 = selected
        int  index = 0;
        bool overlay = false; // Java PackEntry#showHoverOverlay
    };
    PriorityProfiles mPriority;
    size_t mPriorityPage = 0;
    PackSelection mGlobalDraft;
    void switchPriorityPage();
    void openRememberedPackPage(); // the page the resource pack screen was last on
    PackSelection                mPacks;
    std::vector<PackInfo>        mPacksInitial;
    bool                         mPacksLoaded    = false;
    std::string                  mPackSearch;
    float                        mPackScroll[2]  = {0.0f, 0.0f};
    int                          mPackFocusList  = -1;
    int                          mPackFocusIndex = -1;
    int                          mPackWheelList  = -1; // list under the cursor at the last render (-1 none)
    std::vector<PackRowHit>      mPackRows;

    // Edit Game Rules: Bedrock's defaults (the rules the screen can show), the values being edited, the text of
    // each integer rule's box (Java keeps invalid text and disables Done) and the list scroll.
    std::vector<GameRuleValue>   mRuleDefaults;
    bool                         mRulesLoaded = false;
    std::vector<GameRuleValue>   mRuleEdit;
    std::vector<std::string>     mRuleText;
    float                        mRuleScroll  = 0.0f;

    // Active edit field (0=none, 1=worldSearch, 2=formName, 3=formAddress, 4=newWorldName, 5=newWorldSeed,
    // 6=flat preset string, 7=resource pack search, kRuleFieldBase + i = integer game rule i)
    static constexpr int         kRuleFieldBase = 100;
    int                          mFocusedField = 0;
    std::string*                 focusedText() noexcept;
    // Cursor / selection of the focused text box; reset to the end of the text whenever the focus moves.
    TextEditState                mEdit;
    int                          mEditField = 0;
    TextEditState*               focusedEdit() noexcept;
    TextEditState const*         editFor(int fieldId) noexcept { return (mFocusedField == fieldId) ? focusedEdit() : nullptr; }
    size_t                       focusedMaxCodepoints() const noexcept;

    // Frame hit-test buffers (rebuilt each render pass)
    std::vector<ButtonHit>       mButtons;
    std::vector<SliderHit>       mSliders;
    std::vector<EditHit>         mEdits;
    std::vector<std::pair<Rect, int>> mListRows;

    // Splash text
    std::string                  mSplashText = "1.20.5+ Native Java UI!";
};

} // namespace javaui::ui
