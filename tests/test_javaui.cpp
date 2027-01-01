// xmake's release mode appends -DNDEBUG after add_undefines, so force assertions on here.
#undef NDEBUG

#include "core/DisconnectInfo.h"
#include "core/FlatWorld.h"
#include "core/GameRules.h"
#include "core/HudModel.h"
#include "core/HudControlCache.h"
#include "core/InventoryActions.h"
#include "core/QuickMove.h"
#include "core/JavaTheme.h"
#include "core/JavaUIConfig.h"
#include "core/TransitionCover.h"
#include "core/JoinDialogs.h"
#include "core/Lang.h"
#include "core/RakNetPinger.h"
#include "core/ResourcePacks.h"
#include "core/SettingsModel.h"
#include "core/TabListModel.h"
#include "core/TextEdit.h"
#include "core/TooltipModel.h"
#include "core/WorldScanner.h"
#include "ui/HudRenderer.h"
#include "ui/JavaWidgets.h"
#include "ui/MenuRouter.h"
#include "ui/TabListRenderer.h"
#include "ui/TooltipRenderer.h"

#include "core/PackImporter.h"
#include <filesystem>
#include <random>
#include <cassert>
#include <chrono>
#include <fstream>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <set>
#include <string>
#include <vector>

namespace {

using namespace javaui;
using namespace javaui::ui;

class MockRenderer final : public IRenderer {
public:
    int                      fillCount   = 0;
    int                      borderCount = 0;
    int                      textCount   = 0;
    int                      clipDepth   = 0;
    std::vector<std::string> texts;
    std::vector<Rect>        textRects;
    std::vector<std::pair<Rect, Color>> fills;

    void fillRect(Rect const& r, Color const& c) override {
        assert(std::isfinite(r.x0) && std::isfinite(r.y0) && std::isfinite(r.x1) && std::isfinite(r.y1));
        assert(std::isfinite(c.a));
        ++fillCount;
        fills.emplace_back(r, c);
    }

    bool hasFill(float x0, float y0, float x1, float y1, float alpha) const {
        for (auto const& [r, c] : fills) {
            if (std::abs(r.x0 - x0) < 0.01f && std::abs(r.y0 - y0) < 0.01f && std::abs(r.x1 - x1) < 0.01f
                && std::abs(r.y1 - y1) < 0.01f && std::abs(c.a - alpha) < 0.01f) {
                return true;
            }
        }
        return false;
    }

    void drawBorder(Rect const& r, Color const& /*c*/, float /*thickness*/) override {
        assert(std::isfinite(r.x0) && std::isfinite(r.y0) && std::isfinite(r.x1) && std::isfinite(r.y1));
        ++borderCount;
    }

    void drawText(Rect const& r, std::string_view text, Color const& /*c*/, float /*scale*/, TextAlign /*align*/, bool /*shadow*/) override {
        ++textCount;
        texts.emplace_back(text);
        textRects.push_back(r);
    }

    float measureText(std::string_view text, float scale) override {
        return static_cast<float>(text.size()) * 6.0f * scale;
    }

    int                      clipPushes  = 0;
    std::vector<Rect>        clipRects;
    void pushClip(Rect const& r) override {
        ++clipDepth;
        ++clipPushes;
        clipRects.push_back(r);
    }
    void popClip() override {
        assert(clipDepth > 0);
        --clipDepth;
    }
};

void testConfigDefaultsAndBackwardCompat() {
    auto def = JavaUIConfig::defaults();
    assert(def.enabled == true);
    assert(!JavaUIConfig::parseJson("{}").embeddedPpo);
    assert(JavaUIConfig::parseJson("{}").guiScalePercent == 100);
    assert(JavaUIConfig::parseJson(R"({"guiScalePercent":0})").guiScalePercent == 50);
    assert(JavaUIConfig::parseJson(R"({"guiScalePercent":999})").guiScalePercent == 150);
    assert(JavaUIConfig::effectiveScale(150, 640, 360) == 1.5f);
    assert(JavaUIConfig::effectiveScale(150, 400, 320) == 1.25f);
    assert(JavaUIConfig::effectiveScale(100, 300, 200) == 1.0f);
    assert(JavaUIConfig::effectiveScale(50, 300, 200) == 0.5f);
    // The size on screen (draw scale x Bedrock's scale) does not depend on Bedrock's GUI scale.
    assert(JavaUIConfig::automaticGuiScale(2560, 1440) == 5.0f && JavaUIConfig::automaticGuiScale(1920, 1080) == 4.0f);
    assert(JavaUIConfig::automaticGuiScale(200, 100) == 1.0f && JavaUIConfig::automaticGuiScale(9999, 9999) == 8.0f);
    for (int percent : {50, 60, 100, 150}) {
        float const expected = JavaUIConfig::effectiveScale(percent, 512, 288) * 5.0f;
        for (float bedrock : {1.0f, 2.5f, 3.0f, 4.0f, 5.0f}) {
            float const draw = JavaUIConfig::effectiveScale(percent, 2560 / bedrock, 1440 / bedrock, 2560, 1440);
            assert(std::abs(draw * bedrock - expected) < 0.001f);
        }
    }
    assert(JavaUIConfig::effectiveScale(60, 512, 288, 0, 0) == JavaUIConfig::effectiveScale(60, 512, 288));
    // Frame rate: 0 is Bedrock's unlimited, and only its own choices are written.
    std::vector<int> const rates{0, 30, 60, 120, 144, 240};
    assert(frameRateToOption(260, rates) == 0 && frameRateFromOption(0) == 260.0f);
    assert(frameRateToOption(30, rates) == 30 && frameRateToOption(110, rates) == 120 && frameRateToOption(250, rates) == 240);
    assert(frameRateToOption(110, {}) == 110 && frameRateFromOption(144) == 144.0f);
    assert(JavaUIConfig::parseJson("{}").menu.allowGraphicsSwitch);
    assert(!JavaUIConfig::parseJson(R"({"menu":{"allowGraphicsSwitch":false}})").menu.allowGraphicsSwitch);
    def.menu.allowGraphicsSwitch = false;
    assert(!JavaUIConfig::parseJson(def.toJson()).menu.allowGraphicsSwitch);
    def.menu.allowGraphicsSwitch = true;
    def.embeddedPpo = true;
    assert(JavaUIConfig::parseJson(def.toJson()).embeddedPpo);
    std::string cfgText = R"({"packs":[{"source":"A","enabled":true}],"servers":[{"match":"example","packs":["B"]}],"unknown":42})";
    std::string statusText = R"({"hookInstalled":true,"localWorld":true,"currentServer":"World [local]","stagedPacks":[{"source":"A","uuid":"a-id"},{"source":"B","uuid":"b-id"}]})";
    auto profiles = readProfiles(cfgText, statusText, true);
    assert(profiles.pages.size() == 3 && !profiles.dirty());
    assert(profiles.pages[2].match == "World");
    assert(!profiles.liveReload);
    assert(readProfiles(R"({"hotReload":{"allowExternalRestack":true,"diagComposeTrace":true}})", statusText, true).liveReload);
    assert(profiles.pages[1].packs.selected.at(0).uuid == "B");
    assert(profiles.pages[1].packs.select(0));
    assert(profiles.pages[2].packs.unselect(0));
    assert(profiles.dirty() && !mergeProfiles(profiles, cfgText + " "));
    auto merged = mergeProfiles(profiles, cfgText);
    assert(merged && merged->find("unknown") != std::string::npos);
    auto reread = readProfiles(*merged, statusText, true);
    assert(reread.pages[0].packs.selected.size() == 1);
    assert(reread.pages[1].packs.selected.at(0).uuid == "A");
    assert(reread.pages[1].packs.selected.at(1).uuid == "B");
    assert(reread.pages[2].packs.selected.empty());
    assert(readProfiles(cfgText, "{}", false).pages.empty());
    {
        // The world is matched by its own name while the status shows the server name.
        std::string const cfg = R"({"packs":[],"servers":[{"match":"My World","packs":["B"]}]})";
        std::string const st  = R"({"hookInstalled":true,"localWorld":true,"currentServer":"Player [local]","activeProfile":"My World","stagedPacks":[{"source":"B","uuid":"b-id"}]})";
        auto const p = readProfiles(cfg, st, true);
        assert(p.pages.size() == 2 && p.active == 1 && p.pages[p.active].match == "My World");
    }
    {
        // Turning PPO off removes its staged copies, and nothing that merely has their name.
        namespace fs = std::filesystem;
        auto const root = fs::temp_directory_path() / ("javaui_ppo_test_" + std::to_string(std::random_device{}()));
        auto const pack = [&](char const* dir, char const* uuid) {
            fs::create_directories(root / dir);
            std::ofstream(root / dir / "manifest.json") << R"({"format_version":2,"header":{"name":"x","uuid":")" << uuid
                << R"(","version":[1,0,0]},"modules":[{"type":"resources","uuid":"11111111-1111-4111-8111-111111111111","version":[1,0,0]}]})";
        };
        char const* const a1 = "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa";
        char const* const b1 = "bbbbbbbb-bbbb-4bbb-8bbb-bbbbbbbbbbbb";
        pack("stage/ours", a1);
        pack("stage/replaced", b1);
        pack("stage/JavaUI_Pack", b1);
        pack("outside", a1);
        std::ofstream(root / "stage" / ppo::kManagedFileName) << R"({"version":1,"dirs":{"ours":{"source":"a","uuid":")" << a1
            << R"("},"replaced":{"source":"r","uuid":")" << a1 << R"("},"JavaUI_Pack":{"source":"j","uuid":")" << a1
            << R"("},"../outside":{"source":"o","uuid":")" << a1 << R"("},"..":{"source":"p","uuid":")" << a1 << R"("}}})";
        ppo::ImportOptions off;
        off.srcDir   = root / "packs";
        off.stageDir = root / "stage";
        off.enabled  = false;
        auto const result = ppo::importPacks(off);
        assert(result.errors.empty() && result.warnings.size() == 4);
        assert(!fs::exists(root / "stage/ours") && fs::exists(root / "stage/replaced/manifest.json"));
        assert(fs::exists(root / "stage/JavaUI_Pack/manifest.json") && fs::exists(root / "outside/manifest.json"));
        fs::remove_all(root);
    }
    assert(profiles.active == 0 && reread.active == 2 && readProfiles(*merged, statusText, false).active == 0);
    assert(packDisplayName("very round \nby looshy", "") == "very round by looshy" && packDisplayName("a  b\r\n", "") == "a b");
    {
        std::string const state = R"({"hookInstalled":true,"stagedPacks":[{"source":"a.mcpack","uuid":"u-a","name":"A"},{"source":"b.mcpack","uuid":"u-b","name":"B"}]})";
        auto const withIcons = readProfiles(R"({"packs":[]})", state, false, {{"u-b", "C:/b.png"}});
        assert(withIcons.pages.size() == 1 && withIcons.pages[0].packs.available.size() == 2);
        for (auto const& p : withIcons.pages[0].packs.available) assert(p.iconPath == (p.name == "B" ? "C:/b.png" : ""));
    }
    assert(def.uiStyle == UiStyle::Modern_1_20_5);
    assert(def.menu.enabled && def.hud.enabled && def.tab.enabled && def.container.enabled);
    assert(def.container.shortcutsEnabled && def.container.shortcutHotbarSwap && def.container.shortcutOffhandSwap);
    assert(def.container.offhandSwapKeyVk == 0x46);
    assert(def.container.shortcutHoverDrop && def.container.shortcutDoubleClick);

    // Roundtrip serialization
    def.uiStyle                    = UiStyle::Classic_1_20_4;
    def.container.offhandSwapKeyVk = 'V';
    def.servers.push_back(SavedServer{"Test Server", "play.example.com", 19132, true, 12345});
    std::string json   = def.toJson();
    auto        parsed = JavaUIConfig::parseJson(json);
    assert(parsed.uiStyle == UiStyle::Classic_1_20_4);
    assert(parsed.container.offhandSwapKeyVk == 'V');
    assert(parsed.servers.size() == 1);
    assert(parsed.servers[0].host == "play.example.com");
    assert(parsed.servers[0].port == 19132);

    // Backward compatibility: legacy partial config should keep defaults for missing new fields
    auto partial = JavaUIConfig::parseJson(R"({ "enabled": true, "hud": { "javaScoreboard": false }, "container": { "shortcutHotbarSwap": true } })");
    assert(partial.enabled == true);
    assert(partial.uiStyle == UiStyle::Modern_1_20_5);
    assert(partial.hud.javaScoreboard == false);
    assert(partial.hud.javaOffhandSlot == true);
    assert(partial.hud.javaStatusEffects == true);
    assert(partial.hud.javaHotbar == false); // schema v1 -> v2 migration disables overlapping hotbar
    assert(partial.container.shortcutsEnabled == true);
    assert(partial.container.offhandSwapKeyVk == 0x46);
    assert(partial.tab.maxRowsPerColumn == 20);
    assert(partial.menu.replaceDeathScreen == true);
    auto noDeath = JavaUIConfig::parseJson(R"({ "menu": { "replaceDeathScreen": false } })");
    assert(noDeath.menu.replaceDeathScreen == false);
    assert(JavaUIConfig::parseJson(noDeath.toJson()).menu.replaceDeathScreen == false);
}

void testThemeAndFormatting() {
    auto const& modern  = getJavaPalette(UiStyle::Modern_1_20_5);
    auto const& classic = getJavaPalette(UiStyle::Classic_1_20_4);
    assert(!modern.drawDirtPattern);
    assert(classic.drawDirtPattern);
    assert(modern.btnHoverOutline.r > 0.99f && modern.btnHoverOutline.g > 0.99f && modern.btnHoverOutline.b > 0.99f);
    // Java 1.14+ (incl. 1.20.4) keeps hovered button text white; only the classic face turns blue.
    assert(classic.textHover.r > 0.99f && classic.textHover.g > 0.99f && classic.textHover.b > 0.99f);
    assert(classic.btnFaceHover.b > classic.btnFaceHover.r);
    // Java tooltip frame 0x50 alpha, in-game backdrop 0xC0 -> 0xD0
    assert(std::abs(modern.tooltipBorderTop.a - 80.0f / 255.0f) < 0.001f);
    assert(std::abs(modern.inGameBackdropTop.a - 192.0f / 255.0f) < 0.001f);

    std::string formatted = "\xC2\xA7" "aHello \xC2\xA7" "6World\xC2\xA7" "r!";
    assert(stripMcFormatting(formatted) == "Hello World!");
    auto spans = parseMcFormattedText(formatted);
    assert(spans.size() == 3);
    assert(spans[0].text == "Hello ");
    assert(spans[1].text == "World");
    assert(spans[2].text == "!");
}

void testRakNetParsing() {
    std::string host;
    uint16_t    port = 0;
    assert(parseHostPort("play.example.com:19135", host, port));
    assert(host == "play.example.com" && port == 19135);
    assert(parseHostPort("localhost", host, port));
    assert(host == "localhost" && port == 19132);
    assert(parseHostPort("[2400:8902:e001:300::1]:19133", host, port));
    assert(host == "2400:8902:e001:300::1" && port == 19133);
    assert(parseHostPort("[::1]", host, port));
    assert(host == "::1" && port == 19132);

    ServerPingResult res;
    assert(RakNetPinger::parsePongPayload("MCPE;Survival Realm;712;1.26.60;12;50;123456;Welcome!;Survival", res));
    assert(res.motdLine1 == "Survival Realm");
    assert(res.motdLine2 == "Welcome!");
    assert(res.onlinePlayers == 12 && res.maxPlayers == 50);

    ServerPingResult escaped;
    assert(RakNetPinger::parsePongPayload("MCPE;Sky\\;Network;712;1.26.60;42;100;999;Sub\\;Title;Survival", escaped));
    assert(escaped.motdLine1 == "Sky;Network");
    assert(escaped.motdLine2 == "Sub;Title");
    assert(escaped.onlinePlayers == 42 && escaped.maxPlayers == 100);

    assert(latencyToJavaBars(40, true) == 5);
    assert(latencyToJavaBars(200, true) == 4);
    assert(latencyToJavaBars(450, true) == 3);
    assert(latencyToJavaBars(800, true) == 2);
    assert(latencyToJavaBars(1200, true) == 1);
    assert(latencyToJavaBars(40, false) == 0);
}

TabPlayerEntry makeTabPlayer(std::string name, std::string uuid) {
    TabPlayerEntry e;
    e.name    = std::move(name);
    e.uuidKey = std::move(uuid);
    return e;
}

void testTabListLayoutAndRender() {
    MockRenderer    r;
    TabListSnapshot snap;
    snap.hasListObjective = true;
    for (int i = 0; i < 25; ++i) {
        auto p     = makeTabPlayer("Player" + std::to_string(i), "u" + std::to_string(i));
        p.hasScore = true;
        p.scoreVal = i * 5;
        snap.players.push_back(p);
    }
    sortTabPlayers(snap.players);
    TabModuleConfig cfg;
    auto            lay = computeTabListLayout(snap, cfg, r, 640.0f, 360.0f);
    // Java PlayerTabOverlay: 25 players -> 2 columns x 13 rows.
    assert(lay.visibleCount == 25);
    assert(lay.columns == 2);
    assert(lay.rowsPerCol == 13);
    // j = 48 ("Player10".."Player24"), p = " " + "120" = 24, q = 9 + j + p + 13 = 94.
    assert(lay.maxNameW == 48.0f);
    assert(lay.scoreColW == 24.0f);
    assert(lay.colWidth == 94.0f);
    // r = 640/2 - (94*2 + 5)/2 = 224, first row at y = 10.
    assert(lay.gridX == 224.0f);
    assert(lay.rowsY == 10.0f);
    assert(lay.contentWidth == 193.0f);

    renderJavaTabList(r, snap, cfg, UiStyle::Modern_1_20_5, 640.0f, 360.0f, 1.0);
    // Box: (320 - 96 - 1, 9) .. (320 + 96 + 1, 10 + 13 * 9) at 0x80000000.
    assert(r.hasFill(223.0f, 9.0f, 417.0f, 127.0f, 0.5f));
    // Per-row 0x20FFFFFF fill, 8px tall; second column starts after q + 5px gap.
    assert(r.hasFill(224.0f, 10.0f, 318.0f, 18.0f, 0.125f));
    assert(r.hasFill(323.0f, 10.0f, 417.0f, 18.0f, 0.125f));
    assert(r.hasFill(224.0f, 19.0f, 318.0f, 27.0f, 0.125f));
    // Ping icon at columnX + q - 11 (right edge), tallest bar 8px from the row top.
    assert(r.hasFill(307.0f + 8.0f, 10.0f, 308.0f + 8.0f, 18.0f, 1.0f));
    // Score right-aligned to nameX + j + 1 + p = 233 + 48 + 1 + 24 = 306, i.e. left of the ping icon.
    bool scoreFound = false;
    for (size_t i = 0; i < r.texts.size(); ++i) {
        if (r.texts[i] == "0" && std::abs(r.textRects[i].x1 - 306.0f) < 0.01f) scoreFound = true;
    }
    assert(scoreFound);
    assert(r.clipDepth == 0);
}

void testTabListJavaRules() {
    // PLAYER_COMPARATOR: spectators last, then name ignoring case; local player is not pinned first.
    std::vector<TabPlayerEntry> ps{
        makeTabPlayer("bob", "1"),
        makeTabPlayer("Alice", "2"),
        makeTabPlayer("carl", "3"),
        makeTabPlayer("Dave", "4"),
    };
    ps[2].isSpectator = true;
    ps[3].isLocal     = true;
    sortTabPlayers(ps);
    assert(ps[0].name == "Alice" && ps[1].name == "bob" && ps[2].name == "Dave" && ps[3].name == "carl");

    // Formatting strip keeps UTF-8 continuation bytes (U+30A7 = E3 82 A7).
    assert(stripTabFormatting("\xC2\xA7" "a" "\xE3\x82\xA7" "x") == "\xE3\x82\xA7" "x");
    assert(stripTabFormatting("A\xC2\xA7" "lB\xC2\xA7") == "AB");

    // Visibility: hidden alone in a local world without a list objective.
    TabListSnapshot solo;
    solo.players.push_back(makeTabPlayer("Me", "1"));
    assert(!shouldShowTabList(solo));
    solo.isRemoteServer = true;
    assert(shouldShowTabList(solo));
    solo.isRemoteServer   = false;
    solo.hasListObjective = true;
    assert(shouldShowTabList(solo));

    // Header wrap breaks on spaces and carries formatting to the continuation line.
    MockRenderer r;
    auto         lines = wrapTabText("\xC2\xA7" "eaaaa bbbb cccc", 60.0f, r);
    assert(lines.size() == 2);
    assert(lines[0] == "\xC2\xA7" "eaaaa bbbb");
    assert(lines[1] == "\xC2\xA7" "ecccc");

    // Header pushes the grid down by lines * 9 + 1; footer sits 1px under the grid.
    TabListSnapshot snap;
    snap.isRemoteServer = true;
    snap.header         = "Hello";
    snap.footer         = "Bye";
    snap.players.push_back(makeTabPlayer("A", "1"));
    TabModuleConfig cfg;
    auto            lay = computeTabListLayout(snap, cfg, r, 640.0f, 360.0f);
    assert(lay.headerLines.size() == 1 && lay.footerLines.size() == 1);
    assert(lay.headerY == 10.0f);
    assert(lay.rowsY == 20.0f);
    assert(lay.footerY == 30.0f);
    assert(lay.scoreColW == 0.0f);

    // Old configs with larger limits still load, clamped to Java's 20 rows x 4 columns.
    auto cfgOld = JavaUIConfig::parseJson(R"({"tab":{"maxRowsPerColumn":30,"maxColumns":6}})");
    assert(cfgOld.tab.maxRowsPerColumn == 20 && cfgOld.tab.maxColumns == 4);
}
void testHudGeometryAndRender() {
    auto geo = computeJavaHudGeometry(640.0f, 360.0f, false);
    assert(std::abs(geo.hotbar.width() - 182.0f) < 0.01f);
    assert(std::abs(geo.hotbar.height() - 22.0f) < 0.01f);
    assert(std::abs(geo.offhandSlot.width() - 29.0f) < 0.01f); // Java hotbar_offhand_left is 29x24
    assert(std::abs(geo.offhandSlot.height() - 24.0f) < 0.01f);
    assert(std::abs(geo.xpLevelY - (360.0f - 35.0f)) < 0.01f);
    assert(std::abs(geo.xpBar.width() - 182.0f) < 0.01f);
    assert(std::abs(geo.healthRow.y0 - (360.0f - 39.0f)) < 0.01f);
    assert(std::abs(geo.armorRow.y0 - (360.0f - 49.0f)) < 0.01f);

    assert(formatEffectDurationJava(20 * 65) == "1:05");
    assert(formatEffectDurationJava(-1) == "**:**");
    assert(isBeneficialMobEffect(1) == true);   // Speed
    assert(isBeneficialMobEffect(19) == false); // Poison
    assert(isBeneficialMobEffect(24) == false && isBeneficialMobEffect(25) == false); // Levitation, Fatal Poison
    assert(isBeneficialMobEffect(26) == true && mobEffectShortGlyph(26) == "CN");     // Conduit Power

    MockRenderer r;
    HudSnapshot  snap;
    snap.inWorld        = true;
    snap.hasOffhandItem = true;
    snap.health         = 15.0f;
    snap.maxHealth      = 20.0f;
    snap.absorption     = 4.0f;
    snap.armor          = 12;
    snap.hunger         = 17;
    snap.isUnderwater   = true;
    snap.air            = 180;
    snap.maxAir         = 300;
    snap.xpLevel        = 30;
    snap.xpProgress     = 0.65f;
    snap.heldItemName   = "\xC2\xA7" "bDiamond Sword";
    snap.heldItemAlpha  = 1.0f;
    snap.effects.push_back(HudEffectEntry{1, "Speed", 1, 400, true, false, mobEffectAccentColor(1)});
    snap.effects.push_back(HudEffectEntry{19, "Poison", 0, 120, false, false, mobEffectAccentColor(19)});
    snap.bossBars.push_back(HudBossBarEntry{"Ender Dragon", 0.72f, 0, 2});
    snap.scoreboard.visible = true;
    snap.scoreboard.title   = "\xC2\xA7" "eScore";
    snap.scoreboard.entries.push_back(HudScoreEntry{"Alice", 42});

    HudModuleConfig cfg;
    cfg.javaHotbar       = true;
    cfg.javaStatusBars   = true;
    cfg.javaXpBar        = true;
    cfg.javaHeldItemName = true;
    renderJavaHud(r, snap, cfg, UiStyle::Modern_1_20_5, 640.0f, 360.0f, 2.0);
    assert(r.fillCount > 100);
    assert(r.textCount > 5);
    assert(r.clipDepth == 0);
}

void testTooltipLayoutAndRender() {
    MockRenderer r;
    auto         lines = splitHoverTextLines("\xC2\xA7" "bDiamond Pickaxe\n\xC2\xA7" "7Efficiency V\n\xC2\xA7" "7Unbreaking III");
    assert(lines.size() == 3);

    TooltipData td{lines, 620.0f, 100.0f}; // Near right edge -> should flip left
    auto        lay = computeTooltipLayout(td, r, 640.0f, 360.0f);
    assert(lay.valid);
    assert(lay.box.x1 <= 636.0f);
    assert(lay.box.x0 < 620.0f);

    assert(!renderJavaTooltip(r, {}, UiStyle::Modern_1_20_5, 640.0f, 360.0f));
    assert(r.fillCount == 0 && r.textCount == 0);
    assert(renderJavaTooltip(r, td, UiStyle::Modern_1_20_5, 640.0f, 360.0f));
    assert(r.fillCount > 10);
    assert(r.textCount == 3);

    assert(matchesTooltipTitle("Ender Pearl\r\nDetails", "§fEnder Pearl"));
    assert(matchesTooltipTitle("§bエンダーパール", "エンダーパール"));
    assert(!matchesTooltipTitle("Equipment", "Ender Pearl"));
    using A = TooltipAction;
    assert(tooltipAction(false, true, true, true, true) == A::Vanilla);
    assert(tooltipAction(true, false, true, false, true) == A::Vanilla);
    assert(tooltipAction(true, true, false, true, true) == A::Vanilla);
    assert(tooltipAction(true, true, true, true, false) == A::Hide);
    assert(tooltipAction(true, true, true, false, false) == A::Vanilla);
    assert(tooltipAction(true, true, true, false, true) == A::Draw);
    int ctx{}, slot{}, button{};
    TooltipPass pass{&ctx};
    assert(pass.route(&ctx, &slot, A::Draw) == A::Draw);
    pass.owner = &slot;
    assert(pass.route(&ctx, &slot, A::Draw) == A::Hide);
    assert(pass.route(&ctx, &button, A::Draw) == A::Vanilla);
    assert(pass.route(&button, &slot, A::Draw) == A::Vanilla);
    pass = {};
    assert(pass.route(&ctx, &slot, A::Draw) == A::Vanilla);
    for (float x : {0.f, 639.f}) for (float y : {0.f, 359.f}) {
        auto edge = computeTooltipLayout({lines, x, y}, r, 640, 360);
        assert(edge.valid && edge.box.x0 >= 1 && edge.box.y0 >= 1);
        assert(edge.box.x1 <= 639 && edge.box.y1 <= 359);
    }
}

void testJavaScreenRules() {
    // Tooltip: single line -> 8px text block, background extends 3px; positioned at (mouse + 12, mouse - 12).
    MockRenderer r;
    TooltipData  one{{"Stone"}, 100.0f, 100.0f};
    auto         lay = computeTooltipLayout(one, r, 640.0f, 360.0f);
    assert(lay.valid);
    assert(lay.box.x0 == 109.0f && lay.box.y0 == 85.0f);
    assert(lay.box.width() == 36.0f && lay.box.height() == 14.0f);
    TooltipData three{{"A", "B", "C"}, 100.0f, 100.0f};
    assert(computeTooltipLayout(three, r, 640.0f, 360.0f).box.height() == 36.0f);

    // Java SelectWorldScreen date (FormatStyle.SHORT, en_US)
    assert(WorldScanner::formatJavaShortDateTime(0).empty());
    std::string const stamp = WorldScanner::formatJavaShortDateTime(1700000000, false);
    {
        std::string const ja = WorldScanner::formatJavaShortDateTime(1700000000, true); // 2023/11/1x
        assert(ja.rfind("2023/11/", 0) == 0 && ja.find(':') != std::string::npos && ja.find("M") == std::string::npos);
    }
    assert(stamp.find(", ") != std::string::npos && (stamp.find("AM") != std::string::npos || stamp.find("PM") != std::string::npos));

    // Server list: Edit replaces the selected entry; buttons play the click sound.
    JavaUIConfig cfg = JavaUIConfig::defaults();
    cfg.servers.clear();
    cfg.servers.push_back(SavedServer{"Old", "old.host", 19132, true, 0});
    RakNetPinger  pinger;
    int           clicks    = 0;
    int           connects  = 0;
    MenuCallbacks cbs;
    cbs.onPlayClick     = [&]() { ++clicks; };
    cbs.onConnectServer = [&](SavedServer const&) { ++connects; };
    MenuRouter      router(cfg, pinger, std::move(cbs));
    LiveMenuContext ctx;
    PointerInput    ptr{320.0f, 180.0f};

    router.openScreen(MenuScreenId::Servers);
    router.render(r, 640.0f, 360.0f, ptr, ctx, 1.0);
    router.onMouseDown(320.0f, 50.0f, 0, 1.0, ctx); // select row 0 (rows start at y = 36)
    router.render(r, 640.0f, 360.0f, ptr, ctx, 1.1);
    router.onMouseDown(200.0f, 342.0f, 0, 2.0, ctx); // Edit (cx - 154, height - 28, 70x20)
    assert(router.currentScreen() == MenuScreenId::AddServer);
    assert(clicks == 1);
    router.render(r, 640.0f, 360.0f, ptr, ctx, 2.1);
    for (int i = 0; i < 8; ++i) router.onKeyDown(0x08, false, 2.2, ctx); // clear "old.host"
    for (char c : std::string("new.host:25565")) router.onCharInput(c);
    router.onKeyDown(0x0D, false, 2.3, ctx);
    assert(router.currentScreen() == MenuScreenId::Servers);
    assert(cfg.servers.size() == 1 && cfg.servers[0].host == "new.host" && cfg.servers[0].port == 25565);
    assert(cfg.servers[0].name == "Old");

    // Direct Connection: "Join Server" stays disabled until the address parses.
    router.openScreen(MenuScreenId::DirectConnect);
    for (int i = 0; i < 32; ++i) router.onKeyDown(0x08, false, 2.9, ctx); // empty the remembered address
    router.render(r, 640.0f, 360.0f, ptr, ctx, 3.0);
    router.onMouseDown(320.0f, 90.0f + 108.0f + 10.0f, 0, 3.1, ctx);
    assert(connects == 0);
    assert(r.clipDepth == 0);
}
void testOfficialJavaInventoryShortcuts() {
    ContainerModuleConfig    cfg;
    InventoryShortcutPlanner planner;
    SlotRef                  invSlot{"inventory_items", 5};
    SlotRef                  hotSlot{"hotbar_items", 2};

    // 1-9 hotbar swap
    auto a1 = planner.onKeyDown('3', false, false, invSlot, true, false, cfg);
    assert(a1.kind == InventoryActionKind::SwapWithHotbar && a1.hotbarSlot == 2);

    // Same hotbar slot should be a no-op
    auto aSame = planner.onKeyDown('3', false, false, hotSlot, true, false, cfg);
    assert(aSame.kind == InventoryActionKind::None);

    // Creative grid / search results ("recipe_book") must never reach handleSwap / drop (client crash).
    {
        SlotRef const creative{"recipe_book", 4};
        for (int vk : {'1', '5', '9', 'F', 'Q'}) {
            assert(planner.onKeyDown(vk, false, false, creative, true, false, cfg).kind == InventoryActionKind::None);
            assert(planner.onKeyDown(vk, true, false, creative, true, false, cfg).kind == InventoryActionKind::None);
        }
        InventoryShortcutPlanner clickPlanner;
        (void)clickPlanner.onLeftClick(1.00, false, creative, true, true, cfg);
        assert(clickPlanner.onLeftClick(1.10, false, creative, true, true, cfg).kind == InventoryActionKind::None);
        assert(clickPlanner.onLeftClick(1.20, true, creative, true, true, cfg).kind == InventoryActionKind::None);
        // Result slots: a hotbar key takes the result, nothing else happens to them.
        SlotRef const result{"crafting_output_items", 0};
        assert(planner.onKeyDown('2', false, false, result, true, false, cfg).kind == InventoryActionKind::SwapWithHotbar);
        assert(planner.onKeyDown('F', false, false, result, true, false, cfg).kind == InventoryActionKind::None);
        assert(isShortcutCollection("inventory_items") && isSwapTargetCollection("container_items"));
        assert(!isShortcutCollection("recipe_book") && !isSwapTargetCollection("anvil_result_items"));
    }

    // F offhand swap
    auto aF = planner.onKeyDown('F', false, false, invSlot, true, false, cfg);
    assert(aF.kind == InventoryActionKind::SwapWithOffhand);

    // Q = drop 1, Ctrl+Q = drop stack
    auto aQ  = planner.onKeyDown('Q', false, false, invSlot, true, false, cfg);
    auto aCQ = planner.onKeyDown('Q', true, false, invSlot, true, false, cfg);
    assert(aQ.kind == InventoryActionKind::DropOne);
    assert(aCQ.kind == InventoryActionKind::DropStack);

    // No drop if cursor already holds an item or slot is empty
    assert(planner.onKeyDown('Q', false, false, invSlot, false, false, cfg).kind == InventoryActionKind::None);
    assert(planner.onKeyDown('Q', false, false, invSlot, true, true, cfg).kind == InventoryActionKind::None);

    // Double-click gather into cursor
    auto c1 = planner.onLeftClick(1.00, false, invSlot, false, true, cfg);
    assert(c1.kind == InventoryActionKind::None);
    auto c2 = planner.onLeftClick(1.15, false, invSlot, false, true, cfg);
    assert(c2.kind == InventoryActionKind::GatherToCursor);

    // Java's window is 250 ms; an item still in the slot means there is nothing to gather.
    (void)planner.onLeftClick(1.50, false, invSlot, false, true, cfg);
    assert(planner.onLeftClick(1.76, false, invSlot, false, true, cfg).kind == InventoryActionKind::None);
    assert(planner.onLeftClick(1.80, false, invSlot, true, true, cfg).kind == InventoryActionKind::None);
    planner.reset();

    // Shift + click while the cursor holds an item: this slot only. The second click of a double-click: all of them,
    // although the first one has emptied the slot.
    assert(planner.onLeftClick(2.00, true, invSlot, true, true, cfg).kind == InventoryActionKind::QuickMoveOne);
    assert(planner.onLeftClick(2.15, true, invSlot, false, true, cfg).kind == InventoryActionKind::BulkQuickMoveSame);
    assert(planner.onLeftClick(3.00, true, invSlot, true, true, cfg).kind == InventoryActionKind::QuickMoveOne);
    assert(planner.onLeftClick(3.30, true, invSlot, true, true, cfg).kind == InventoryActionKind::QuickMoveOne);
    assert(planner.onLeftClick(3.40, true, hotSlot, true, true, cfg).kind == InventoryActionKind::QuickMoveOne);
    planner.reset();
    // Empty cursor: the second click moves the rest only if the slot still has an item.
    assert(planner.onLeftClick(4.00, true, invSlot, true, false, cfg).kind == InventoryActionKind::QuickMoveOne);
    assert(planner.onLeftClick(4.10, true, invSlot, false, false, cfg).kind == InventoryActionKind::None);
    assert(planner.onLeftClick(4.20, true, invSlot, true, false, cfg).kind == InventoryActionKind::BulkQuickMoveSame);
    // Result slots are left to Bedrock; the right button moves as well, without double-clicks.
    assert(planner.onLeftClick(5.00, true, SlotRef{"crafting_output_items", 0}, true, false, cfg).kind == InventoryActionKind::None);
    assert(planner.onLeftClick(6.00, true, invSlot, true, false, cfg, true).kind == InventoryActionKind::QuickMoveOne);
    assert(planner.onLeftClick(6.10, true, invSlot, true, false, cfg, true).kind == InventoryActionKind::QuickMoveOne);
    assert(planner.onLeftClick(6.20, false, invSlot, true, false, cfg, true).kind == InventoryActionKind::None);

    // Mouse buttons in key bindings (MouseAction button - 100).
    assert(bedrockKeyToVk(-97) == 0x04 && bedrockKeyToVk(-95) == 0x05 && bedrockKeyToVk(-94) == 0x06);
    assert(bedrockKeyToVk(-99) == 0 && bedrockKeyToVk(-98) == 0 && bedrockKeyToVk(0) == 0 && bedrockKeyToVk('Q') == 'Q');
    {
        InventoryKeybinds mouse = InventoryKeybinds::defaults();
        assert(parseOptionsTxtKeybindsText("keyboard_type_0_key.hotbar.4:-95\nkeyboard_type_0_key.drop:-94\n"
                                           "keyboard_type_0_key.pickItem:-97\n", mouse));
        auto const side = planner.onKeyDown(0x05, false, false, invSlot, true, false, cfg, mouse);
        assert(side.kind == InventoryActionKind::SwapWithHotbar && side.hotbarSlot == 3);
        assert(planner.onKeyDown(0x06, false, false, invSlot, true, false, cfg, mouse).kind == InventoryActionKind::None);
        // Pick item: creative, empty cursor, a slot with an item (the creative grid as well).
        auto pick = [&](SlotRef const& slot, bool item, bool cursor, bool creative) {
            return planner.onKeyDown(0x04, false, false, slot, item, cursor, cfg, mouse, creative).kind;
        };
        assert(pick(invSlot, true, false, true) == InventoryActionKind::CloneToCursor);
        assert(pick(SlotRef{"recipe_book", 4}, true, false, true) == InventoryActionKind::CloneToCursor);
        assert(pick(invSlot, true, false, false) == InventoryActionKind::None);
        assert(pick(invSlot, false, false, true) == InventoryActionKind::None);
        assert(pick(invSlot, true, true, true) == InventoryActionKind::None);
    }

    // Custom Bedrock keybinds parsed from options.txt (Q=hotbar.5, F=hotbar.4, G=drop)
    // keyboard_type_0_ must take precedence over keyboard_type_1_ even when type_1 appears later.
    std::string const sampleOptions =
        "keyboard_type_0_key.drop:71\n"
        "keyboard_type_0_key.hotbar.1:49\n"
        "keyboard_type_0_key.hotbar.2:50\n"
        "keyboard_type_0_key.hotbar.3:51\n"
        "keyboard_type_0_key.hotbar.4:70\n"
        "keyboard_type_0_key.hotbar.5:81\n"
        "keyboard_type_0_key.hotbar.6:82\n"
        "keyboard_type_0_key.hotbar.7:90\n"
        "keyboard_type_0_key.hotbar.8:67\n"
        "keyboard_type_0_key.hotbar.9:57\n"
        "keyboard_type_1_key.drop:81\n"
        "keyboard_type_1_key.hotbar.5:53\n";

    InventoryKeybinds customBinds = InventoryKeybinds::defaults();
    assert(parseOptionsTxtKeybindsText(sampleOptions, customBinds));
    assert(customBinds.dropVk == 'G');
    assert(customBinds.hotbarVks[3] == 'F');
    assert(customBinds.hotbarVks[4] == 'Q');
    assert(customBinds.hotbarVks[5] == 'R');
    assert(customBinds.hotbarVks[6] == 'Z');
    assert(customBinds.hotbarVks[7] == 'C');

    // Q must swap with hotbar slot 5 (index 4) and NEVER drop!
    auto qSwap = planner.onKeyDown('Q', false, false, invSlot, true, false, cfg, customBinds);
    assert(qSwap.kind == InventoryActionKind::SwapWithHotbar && qSwap.hotbarSlot == 4);

    // F collides with hotbar slot 4 (index 3) -> hotbar swap wins over default offhand 'F'
    auto fSwap = planner.onKeyDown('F', false, false, invSlot, true, false, cfg, customBinds);
    assert(fSwap.kind == InventoryActionKind::SwapWithHotbar && fSwap.hotbarSlot == 3);

    // R / Z / C swap with hotbar slots 6 / 7 / 8
    assert(planner.onKeyDown('R', false, false, invSlot, true, false, cfg, customBinds).hotbarSlot == 5);
    assert(planner.onKeyDown('Z', false, false, invSlot, true, false, cfg, customBinds).hotbarSlot == 6);
    assert(planner.onKeyDown('C', false, false, invSlot, true, false, cfg, customBinds).hotbarSlot == 7);

    // G / Ctrl+G perform hover drop
    assert(planner.onKeyDown('G', false, false, invSlot, true, false, cfg, customBinds).kind == InventoryActionKind::DropOne);
    assert(planner.onKeyDown('G', true, false, invSlot, true, false, cfg, customBinds).kind == InventoryActionKind::DropStack);

    // Even when shortcutHotbarSwap is disabled, Q (bound to hotbar) must NOT fall through to drop
    ContainerModuleConfig noHotbarCfg = cfg;
    noHotbarCfg.shortcutHotbarSwap    = false;
    assert(planner.onKeyDown('Q', false, false, invSlot, true, false, noHotbarCfg, customBinds).kind == InventoryActionKind::None);
    assert(planner.onKeyDown('F', false, false, invSlot, true, false, noHotbarCfg, customBinds).kind == InventoryActionKind::None);

    // Non-colliding offhand key (e.g. 'V') triggers offhand swap
    customBinds.offhandVk = 'V';
    assert(planner.onKeyDown('V', false, false, invSlot, true, false, cfg, customBinds).kind == InventoryActionKind::SwapWithOffhand);

    // Unbound drop key (0) disables hover drop cleanly
    InventoryKeybinds unboundDrop = InventoryKeybinds::defaults();
    assert(parseOptionsTxtKeybindsText("keyboard_type_0_key.drop:0\n", unboundDrop));
    assert(unboundDrop.dropVk == 0);
    assert(planner.onKeyDown('Q', false, false, invSlot, true, false, cfg, unboundDrop).kind == InventoryActionKind::None);

    // Disabled config returns None
    cfg.shortcutsEnabled = false;
    assert(planner.onKeyDown('1', false, false, invSlot, true, false, cfg).kind == InventoryActionKind::None);
}

void testQuickMoveRules() {
    using Route = std::vector<QuickMoveLeg>;
    using Moves = std::vector<StackMove>;
    QuickMoveScreen const inventory{}, chest{true, true, false}, horse{true, false, false}, table{false, false, true};
    assert((quickMoveRoute("container_items", chest) == Route{{"hotbar_items", true}, {"inventory_items", true}}));
    assert((quickMoveRoute("hotbar_items", chest) == Route{{"container_items", false}}));
    assert(quickMoveRoute("inventory_items", horse).empty() && quickMoveRoute("inventory_items", inventory).empty());
    assert((quickMoveRoute("inventory_items", table) == Route{{"crafting_input_items", false}}));
    assert((quickMoveRoute("armor_items", inventory) == Route{{"inventory_items", false}, {"hotbar_items", false}}));
    assert(quickMoveRoute("loom_input_items", inventory).front().collection == "inventory_items");
    assert((quickMoveRoute("brewing_result_items", inventory) == Route{{"hotbar_items", true}, {"inventory_items", true}}));
    for (char const* native : {"loom_result_items", "trade2_result_item", "furnace_output_items", "modded_items"}) {
        assert(quickMoveRoute(native, inventory).empty());
    }

    // Matching stacks first, then one empty slot.
    std::vector<StackView> const slots{{0, false}, {60, true}, {5, false}, {64, true}, {0, false}};
    assert((planQuickMove(10, 64, slots) == Moves{{1, 4}, {0, 6}}));
    assert((planQuickMove(3, 64, slots) == Moves{{1, 3}}));
    assert((planQuickMove(1, 1, {{1, true}, {0, false}}) == Moves{{1, 1}}));
    assert(planQuickMove(5, 64, {{64, true}, {1, false}}).empty());

    // Partial stacks before full ones, never past a full cursor.
    assert((planGather(61, 64, {{64, true}, {1, true}, {1, false}, {1, true}}) == Moves{{1, 1}, {3, 1}, {0, 1}}));
    assert(planGather(64, 64, {{1, true}}).empty());

    assert(gatherRank("crafting_input_items") < gatherRank("container_items"));
    assert(gatherRank("container_items") < gatherRank("inventory_items"));
    assert(gatherRank("inventory_items") < gatherRank("hotbar_items"));
    for (char const* no : {"cursor_items", "combined_hotbar_and_inventory_items", "crafting_output_items", "recipe_search"}) {
        assert(gatherRank(no) < 0);
    }
}

void testMenuRouterScreensAndStyleSwitch() {
    JavaUIConfig cfg = JavaUIConfig::defaults();
    RakNetPinger pinger;
    bool         configChanged = false;
    MenuCallbacks cbs;
    cbs.onConfigChanged = [&]() { configChanged = true; };

    MenuRouter      router(cfg, pinger, std::move(cbs));
    MockRenderer    r;
    LiveMenuContext ctx;
    PointerInput    ptr{320.0f, 180.0f};

    std::vector<MenuScreenId> screens = {
        MenuScreenId::Title,
        MenuScreenId::Worlds,
        MenuScreenId::Servers,
        MenuScreenId::DirectConnect,
        MenuScreenId::AddServer,
        MenuScreenId::Pause,
        MenuScreenId::OptionsHub,
        MenuScreenId::OptionsCategory,
        MenuScreenId::Loading,
        MenuScreenId::Disconnect,
    };

    for (auto sid : screens) {
        router.openScreen(sid);
        router.render(r, 640.0f, 360.0f, ptr, ctx, 1.0);
        assert(r.clipDepth == 0);
    }

    // Java 1.20.5+ loading / connecting / saving screens are translucent (Java 1.21.11 GenericMessageScreen draws
    // "Saving world" over the blurred world); the classic dirt style stays opaque.
    assert(loadingScreenIsTranslucent(UiStyle::Modern_1_20_5, LoadingContextKind::World));
    assert(loadingScreenIsTranslucent(UiStyle::Modern_1_20_5, LoadingContextKind::Server));
    assert(loadingScreenIsTranslucent(UiStyle::Modern_1_20_5, LoadingContextKind::Saving));
    assert(!loadingScreenIsTranslucent(UiStyle::Classic_1_20_4, LoadingContextKind::World));

    // Switch style to Classic 1.20.4 and render Title & Options without errors
    cfg.uiStyle = UiStyle::Classic_1_20_4;
    router.syncJavaUISettingsFromConfig();
    router.openScreen(MenuScreenId::OptionsHub);
    router.render(r, 640.0f, 360.0f, ptr, ctx, 2.0);
    assert(r.clipDepth == 0);

    {
        auto local = JavaUIConfig::defaults();
        int saves = 0;
        MenuCallbacks callbacks;
        callbacks.onConfigChanged = [&] { ++saves; };
        callbacks.onApplySetting = [](auto const&) { assert(false); };
        MenuRouter options(local, pinger, std::move(callbacks));
        options.openScreen(MenuScreenId::OptionsHub);
        options.render(r, 640, 360, ptr, ctx, 2.1);
        assert(options.onMouseDown(350, 40, 0, 2.2, ctx));
        options.render(r, 640, 360, ptr, ctx, 2.3);
        assert(options.onMouseDown(170, 45, 0, 2.4, ctx));
        options.onMouseMove(310, 45, ctx);
        assert(local.guiScalePercent == 100 && saves == 0);
        assert(options.onMouseUp(310, 45, 0));
        assert(local.guiScalePercent == 150 && saves == 1);
        assert(JavaUIConfig::parseJson(local.toJson()).guiScalePercent == 150);
        options.render(r, 640 / 1.5f, 240, ptr, ctx, 2.5);
        assert(options.onMouseDown(62, 45, 0, 2.6, ctx));
        assert(options.onMouseUp(62, 45, 0));
        assert(local.guiScalePercent == 50 && saves == 2);
    }

    {
        auto local = JavaUIConfig::defaults();
        std::vector<int> modes;
        MenuCallbacks callbacks;
        callbacks.onApplySetting = [&](GameSettingItem const& item) {
            assert(item.id == "graphics_mode");
            modes.push_back(item.cycleIndex);
        };
        MenuRouter video(local, pinger, std::move(callbacks));
        video.openScreen(MenuScreenId::OptionsHub);
        video.render(r, 640, 360, ptr, ctx, 2.0);
        assert(video.onMouseDown(200, 120, 0, 2.1, ctx));
        for (int i = 0; i < 3; ++i) {
            video.render(r, 640, 360, ptr, ctx, 3.0 + i);
            assert(video.onMouseDown(360, 45, 0, 3.1 + i, ctx));
        }
        assert((modes == std::vector<int>{1, 2, 0}));
    }

    // Interactive click navigation test: Title -> Singleplayer -> Esc -> Title -> Multiplayer -> Esc -> Title
    bool refreshedWorlds  = false;
    bool refreshedServers = false;
    MenuCallbacks navCbs;
    navCbs.onRefreshWorlds  = [&]() { refreshedWorlds = true; };
    navCbs.onRefreshServers = [&]() { refreshedServers = true; };
    MenuRouter nav(cfg, pinger, std::move(navCbs));
    nav.openScreen(MenuScreenId::Title);
    nav.render(r, 640.0f, 360.0f, {320.0f, 145.0f}, ctx, 3.0);
    // Title baseY = max(logoY+68, floor(360*0.25)+48) = max(111, 138) = 138 -> Singleplayer y=[138,158], Multiplayer y=[162,182]
    assert(nav.onMouseDown(320.0f, 148.0f, 0, 3.1, ctx));
    assert(refreshedWorlds);
    assert(nav.currentScreen() == MenuScreenId::Worlds);
    assert(nav.onKeyDown(0x1B, false, 3.2, ctx)); // Esc back to Title
    assert(nav.currentScreen() == MenuScreenId::Title);

    nav.render(r, 640.0f, 360.0f, {320.0f, 172.0f}, ctx, 3.3);
    assert(nav.onMouseDown(320.0f, 172.0f, 0, 3.4, ctx));
    assert(refreshedServers);
    assert(nav.currentScreen() == MenuScreenId::Servers);
    assert(nav.onKeyDown(0x1B, false, 3.5, ctx)); // Esc back to Title
    assert(nav.currentScreen() == MenuScreenId::Title);

    // Java 26.x LevelLoadingScreen: "Loading terrain..." + 200x2 green bar on black + 70x70 chunk map.
    // (Replaces the old "N%" check: the percentage text is the pre-26 design the user asked to drop.)
    cfg.uiStyle = UiStyle::Modern_1_20_5;
    {
        auto findFill = [](MockRenderer const& m, float x0, float y0, float x1, float y1, uint32_t rgb) {
            Color const want = Color::fromHex(rgb);
            for (auto const& [rc, col] : m.fills) {
                if (std::abs(rc.x0 - x0) < 0.01f && std::abs(rc.y0 - y0) < 0.01f && std::abs(rc.x1 - x1) < 0.01f
                    && std::abs(rc.y1 - y1) < 0.01f && std::abs(col.r - want.r) < 0.01f && std::abs(col.g - want.g) < 0.01f
                    && std::abs(col.b - want.b) < 0.01f) {
                    return true;
                }
            }
            return false;
        };
        LiveMenuContext lctx;
        lctx.loadingKind     = LoadingContextKind::World;
        lctx.loadingProgress = 0.0f;
        router.openScreen(MenuScreenId::Loading);

        // 640x360: map 70x70 at (285,175); bar (220,161)-(420,163); title at y 149.
        MockRenderer lr0;
        router.render(lr0, 640.0f, 360.0f, ptr, lctx, 5.5);
        bool sawTitle = false;
        for (auto const& t : lr0.texts) {
            if (t == "Loading terrain...") sawTitle = true;
            assert(t.find('%') == std::string::npos);
        }
        assert(sawTitle);
        assert(findFill(lr0, 220.0f, 161.0f, 420.0f, 163.0f, 0x000000));
        assert(findFill(lr0, 285.0f, 175.0f, 355.0f, 245.0f, 0x000000));

        MockRenderer lr50;
        lctx.loadingProgress = 0.50f;
        router.render(lr50, 640.0f, 360.0f, ptr, lctx, 99.0);
        // Chunk cells (area / 4) inside the map, optionally of one colour; runs of cells are merged fills.
        auto cellsOf = [](MockRenderer const& m, int rgb) {
            int n = 0;
            for (auto const& [rc, col] : m.fills) {
                if (std::abs(rc.height() - 2.0f) > 0.01f || rc.x0 < 285.0f || rc.x1 > 355.0f || rc.y0 < 175.0f || rc.y1 > 245.0f) continue;
                if (rgb >= 0) {
                    Color const want = Color::fromHex(static_cast<uint32_t>(rgb));
                    if (std::abs(col.r - want.r) > 0.01f || std::abs(col.g - want.g) > 0.01f || std::abs(col.b - want.b) > 0.01f) continue;
                }
                n += static_cast<int>(std::lround(rc.width() / 2.0f));
            }
            return n;
        };
        auto distinctColors = [](MockRenderer const& m) {
            std::vector<uint32_t> seen;
            for (auto const& [rc, col] : m.fills) {
                if (std::abs(rc.height() - 2.0f) > 0.01f || rc.y0 < 175.0f || rc.y1 > 245.0f) continue;
                uint32_t const k = (static_cast<uint32_t>(col.r * 255.0f + 0.5f) << 16) | (static_cast<uint32_t>(col.g * 255.0f + 0.5f) << 8)
                                 | static_cast<uint32_t>(col.b * 255.0f + 0.5f);
                if (std::find(seen.begin(), seen.end(), k) == seen.end()) seen.push_back(k);
            }
            return seen.size();
        };
        assert(cellsOf(lr0, -1) == 0);
        assert(findFill(lr50, 220.0f, 161.0f, 320.0f, 163.0f, 0x00FF00));
        // Halfway: a FULL core plus a frontier spread over many ChunkStatus colours.
        assert(cellsOf(lr50, 0xFFFFFF) > 0 && cellsOf(lr50, -1) < 35 * 35);
        assert(distinctColors(lr50) >= 8);

        MockRenderer lr100;
        lctx.loadingProgress = 1.0f;
        router.render(lr100, 640.0f, 360.0f, ptr, lctx, 100.0);
        assert(findFill(lr100, 220.0f, 161.0f, 420.0f, 163.0f, 0x00FF00));
        assert(cellsOf(lr100, -1) == 35 * 35);        // the whole map is generated
        assert(cellsOf(lr100, 0xFFFFFF) >= 19 * 19);  // rings 0..9 are FULL
    }
    {
        MockRenderer    lr;
        LiveMenuContext lctx;
        lctx.loadingKind = LoadingContextKind::Saving;
        router.openScreen(MenuScreenId::Loading);
        router.render(lr, 640.0f, 360.0f, ptr, lctx, 1.0);
        bool sawSaving = false;
        for (auto const& t : lr.texts) {
            if (t == "Saving world") sawSaving = true;
        }
        assert(sawSaving);
    }
    // Idle server should display "Pinging..." and Bedrock ServerLocator online status overrides raw UDP miss
    {
        JavaUIConfig scfg = JavaUIConfig::defaults();
        scfg.servers.push_back(SavedServer{"Test Server", "play.example.com", 19132});
        RakNetPinger spinger;
        MenuRouter   srouter(scfg, spinger, MenuCallbacks{});
        MockRenderer sr;
        srouter.openScreen(MenuScreenId::Servers);
        srouter.render(sr, 640.0f, 360.0f, ptr, ctx, 1.0);
        bool sawPinging = false;
        for (auto const& t : sr.texts) {
            assert(t.find("Can't connect") == std::string::npos);
            if (t == "Pinging...") sawPinging = true;
        }
        assert(sawPinging);

        ServerPingResult br;
        br.state         = ServerPingResult::State::Online;
        br.latencyMs     = 50;
        br.onlinePlayers = 3;
        br.motdLine1     = "Test Server - PvP server";
        spinger.setBedrockStatus("play.example.com", 19132, br);
        auto got = spinger.getStatus("play.example.com", 19132);
        assert(got.state == ServerPingResult::State::Online);
        assert(got.motdLine1 == "Test Server - PvP server");
        assert(got.onlinePlayers == 3);
    }
    // Java DisconnectedScreen after a failed join / kick.
    {
        auto failed = buildDisconnectText(DisconnectStage::Connecting, std::nullopt, "");
        assert(failed.title == "Failed to connect to the server");
        assert(failed.body == "Disconnected");
        auto full = buildDisconnectText(DisconnectStage::Connecting, 25, "");
        assert(full.body == "The server is full!");
        auto kicked = buildDisconnectText(DisconnectStage::InGame, 55, "You were kicked: spam");
        assert(kicked.title == "Connection Lost");
        assert(kicked.body == "You were kicked: spam"); // the server's own text wins over the code
        assert(disconnectReasonFallback(9999) == "Disconnected");

        assert(disconnectMessageLocKey("%disconnectionScreen.serverFull") == "disconnectionScreen.serverFull");
        assert(disconnectMessageLocKey("disconnectionScreen.notAllowed") == "disconnectionScreen.notAllowed");
        assert(disconnectMessageLocKey("Server is restarting.").empty());
        assert(disconnectMessageLocKey("Kicked").empty());
        assert(disconnectMessageLocKey("").empty());

        MockRenderer wr; // 6px per byte
        auto wrapped = splitFormattedLines(wr, "aaa bbb ccc", 42.0f);
        assert(wrapped.size() == 2 && wrapped[0] == "aaa bbb" && wrapped[1] == "ccc");
        auto paras = splitFormattedLines(wr, "one\ntwo", 600.0f);
        assert(paras.size() == 2 && paras[0] == "one" && paras[1] == "two");
        auto colored = splitFormattedLines(wr, "\xC2\xA7" "caaa bbb", 24.0f); // "aaa" fits, "aaa bbb" does not
        assert(colored.size() == 2);
        assert(colored[1] == "\xC2\xA7" "cbbb"); // red carries onto the wrapped line, like Java
        auto reset = splitFormattedLines(wr, "\xC2\xA7" "caaa" "\xC2\xA7" "r bbb", 24.0f);
        assert(reset.size() == 2 && reset[1] == "bbb");

        MockRenderer    dr;
        LiveMenuContext dctx;
        dctx.disconnectTitle = failed.title;
        dctx.disconnectBody  = "first line\nsecond line";
        router.openScreen(MenuScreenId::Disconnect);
        router.render(dr, 640.0f, 360.0f, ptr, dctx, 1.0);
        bool sawTitle = false, sawFirst = false, sawSecond = false, sawButton = false;
        float firstY = -1.0f, secondY = -1.0f, titleY = -1.0f;
        for (size_t i = 0; i < dr.texts.size(); ++i) {
            if (dr.texts[i] == "Failed to connect to the server") { sawTitle = true; titleY = dr.textRects[i].y0; }
            if (dr.texts[i] == "first line") { sawFirst = true; firstY = dr.textRects[i].y0; }
            if (dr.texts[i] == "second line") { sawSecond = true; secondY = dr.textRects[i].y0; }
            if (dr.texts[i] == "Back to Server List") sawButton = true;
        }
        assert(sawTitle && sawFirst && sawSecond && sawButton);
        // Java 1.21.11 DisconnectedScreen layout: title + 20 (paddings 10 + 10) + two 9px lines + 12 + button 20,
        // plus the outer paddings (10 top, 2 bottom): 91px centred in 360 -> top 134, title 144, lines 173 / 182.
        assert(std::abs(titleY - 144.0f) < 0.01f);
        assert(std::abs(firstY - 173.0f) < 0.01f && std::abs(secondY - 182.0f) < 0.01f);
        assert(dr.clipDepth == 0);
    }
    {
        // Localization: Bedrock language code -> UI language, Java's official translations, English fallback.
        assert(uiLangFromCode("ja_JP") == UiLang::Ja);
        assert(uiLangFromCode("zh_CN") == UiLang::ZhHans);
        assert(uiLangFromCode("zh_TW") == UiLang::ZhHant && uiLangFromCode("zh_HK") == UiLang::ZhHant);
        assert(uiLangFromCode("en_US") == UiLang::En && uiLangFromCode("") == UiLang::En);
        assert(tr("menu.singleplayer", UiLang::Ja) == "シングルプレイ");
        assert(tr("menu.singleplayer", UiLang::ZhHans) == "单人游戏");
        assert(tr("menu.singleplayer", UiLang::ZhHant) == "單人遊戲");
        assert(tr("no.such.key", UiLang::Ja) == "no.such.key");
        for (auto const& it : buildDefaultSettingsList()) {
            assert(it.id != "javaui_style");
            assert(tr(it.label, UiLang::Ja) != it.label); // every settings label has a translation
            for (auto const& c : it.cycleLabels) assert(tr(c, UiLang::ZhHans) != c);
        }

        setUiLang(UiLang::Ja);
        GameSettingItem container;
        container.label   = "javaui.setting.container";
        container.kind    = SettingControlKind::Toggle;
        container.boolVal = true;
        assert(container.displayLabel() == "Java版のコンテナと操作：オン");
        GameSettingItem dist;
        dist.id       = "render_distance";
        dist.label    = "options.renderDistance";
        dist.kind     = SettingControlKind::Slider;
        dist.floatVal = 12.0f;
        dist.step     = 1.0f;
        dist.unit     = "options.chunks";
        assert(dist.displayLabel() == "描画距離：12チャンク");
        assert(buildDisconnectText(DisconnectStage::Connecting, std::nullopt, "").title == "サーバーへの接続に失敗しました");

        JavaUIConfig lcfg = JavaUIConfig::defaults();
        RakNetPinger lpinger;
        MenuRouter   lrouter(lcfg, lpinger, MenuCallbacks{});
        MockRenderer lr;
        lrouter.openScreen(MenuScreenId::Title);
        lrouter.render(lr, 640.0f, 360.0f, PointerInput{-1.0f, -1.0f}, LiveMenuContext{}, 1.0);
        bool sawJa = false;
        for (auto const& t : lr.texts) sawJa = sawJa || t == "シングルプレイ";
        assert(sawJa);
        // Java DeathScreen: title, Respawn / Title Screen, buttons inactive for the first second.
        bool         respawned = false;
        MenuCallbacks dcbs;
        dcbs.onRespawn = [&]() { respawned = true; };
        MenuRouter   drouter(lcfg, lpinger, std::move(dcbs));
        MockRenderer dr;
        LiveMenuContext dctx;
        drouter.openScreen(MenuScreenId::Death);
        dctx.deathElapsedSec = 0.2;
        drouter.render(dr, 640.0f, 360.0f, PointerInput{-1.0f, -1.0f}, dctx, 1.0);
        bool sawDeathTitle = false;
        for (auto const& t : dr.texts) sawDeathTitle = sawDeathTitle || t == "死んでしまった！";
        assert(sawDeathTitle);
        float const respawnY = std::floor(360.0f / 4.0f) + 72.0f + 10.0f;
        drouter.onMouseDown(320.0f, respawnY, 0, 1.0, dctx);
        assert(!respawned); // not yet active
        dctx.deathElapsedSec = 1.2;
        drouter.render(dr, 640.0f, 360.0f, PointerInput{-1.0f, -1.0f}, dctx, 2.0);
        drouter.onMouseDown(320.0f, respawnY, 0, 2.0, dctx);
        assert(respawned);
        assert(drouter.currentScreen() == MenuScreenId::Death);
        drouter.onKeyDown(0x1B, false, 2.1, dctx); // Esc does not close it (Java shouldCloseOnEsc = false)
        assert(drouter.currentScreen() == MenuScreenId::Death);

        setUiLang(UiLang::En);
        assert(container.displayLabel() == "Java Containers & Shortcuts: ON");
        assert(dist.displayLabel() == "Render Distance: 12 chunks");

        // Java AbstractWidget.renderScrollingString: a label wider than the button minus 2px insets is
        // scissored to that area and slides left; a label that fits is centred with no scissor.
        MockRenderer br;
        Rect const   btn = Rect::xywh(10.0f, 20.0f, 150.0f, 20.0f);
        setWidgetClockSec(0.0); // cos = 1 -> phase 1 -> offset = overflow (scrolled to the end)
        drawJavaButton(br, UiStyle::Modern_1_20_5, btn, "Java Containers & Shortcuts: ON", false, true);
        assert(br.clipPushes == 1 && br.clipDepth == 0);
        assert(std::abs(br.clipRects[0].x0 - 12.0f) < 0.01f && std::abs(br.clipRects[0].x1 - 158.0f) < 0.01f);
        float const overflow = 31.0f * 6.0f - 146.0f;          // 40px
        assert(br.texts.size() == 1 && std::abs(br.textRects[0].x0 - (12.0f - overflow)) < 0.01f);
        assert(std::abs(br.textRects[0].y0 - 26.0f) < 0.01f); // (20 + 40 - 9) / 2 + 1
        setWidgetClockSec(std::max(overflow * 0.5, 3.0) * 0.5); // half period: cos = -1 -> phase 0 -> offset 0
        MockRenderer br2;
        drawJavaButton(br2, UiStyle::Modern_1_20_5, btn, "Java Containers & Shortcuts: ON", false, true);
        assert(std::abs(br2.textRects[0].x0 - 12.0f) < 0.01f);
        MockRenderer br3;
        drawJavaButton(br3, UiStyle::Modern_1_20_5, btn, "Done", false, true);
        assert(br3.clipPushes == 0 && br3.texts.size() == 1);
        setWidgetClockSec(0.0);
    }
    (void)configChanged;
}

void testTextEditing() {
    // UTF-8 boundaries: "新規ワールド" is 6 code points / 18 bytes.
    std::string   name = "新規ワールド";
    TextEditState st{name.size(), name.size()};
    assert(textedit::codepointCount(name) == 6);
    textedit::backspace(name, st, false);
    assert(name == "新規ワール" && st.cursor == name.size());

    // Ctrl+A then typing replaces everything.
    textedit::selectAll(name, st);
    assert(st.hasSelection() && textedit::selectedText(name, st) == "新規ワール");
    textedit::insert(name, st, "abc", 32);
    assert(name == "abc" && st.cursor == 3 && !st.hasSelection());

    // Cursor in the middle; Shift+Left selects one code point; delete removes it.
    std::string mixed = "aあb";
    TextEditState m{mixed.size(), mixed.size()};
    textedit::moveTo(mixed, m, textedit::prevBoundary(mixed, m.cursor), false); // before 'b'
    textedit::moveTo(mixed, m, textedit::prevBoundary(mixed, m.cursor), true);  // select 'あ'
    assert(textedit::selectedText(mixed, m) == "あ");
    textedit::deleteForward(mixed, m, false);
    assert(mixed == "ab" && m.cursor == 1);

    // Word jumps and Ctrl+Backspace (Java EditBox#getWordPosition).
    std::string words = "hello big world";
    TextEditState w{words.size(), words.size()};
    assert(textedit::prevWord(words, w.cursor) == 10);
    assert(textedit::nextWord(words, 0) == 6);
    textedit::backspace(words, w, true);
    assert(words == "hello big ");

    // Max length counts code points and keeps the cut on a boundary; controls are dropped.
    std::string full = "1234567890123456789012345678901"; // 31
    TextEditState f{full.size(), full.size()};
    textedit::insert(full, f, "あい\n", 32);
    assert(textedit::codepointCount(full) == 32 && full.back() != '\n');
    assert(full.substr(31) == "あ");

    // A stale cursor (text changed elsewhere) is clamped onto a boundary.
    std::string shortText = "あ";
    TextEditState s{2, 7};
    textedit::clamp(shortText, s);
    assert(s.cursor == 0 && s.anchor == 3);
}


// Clicks the centre of the first drawn text equal to `label` (button labels are drawn inside their button).
bool clickLabel(MenuRouter& router, MockRenderer const& r, std::string_view label, LiveMenuContext const& ctx, double now) {
    for (size_t i = 0; i < r.texts.size(); ++i) {
        if (r.texts[i] != label) continue;
        Rect const& rc = r.textRects[i];
        router.onMouseDown((rc.x0 + rc.x1) * 0.5f, (rc.y0 + rc.y1) * 0.5f, 0, now, ctx);
        return true;
    }
    return false;
}

void testFlatWorld() {
    setUiLang(UiLang::En);
    // Java PresetFlatWorldScreen.save() / fromString() round trip; layers stay bottom first.
    FlatWorldSettings const def = defaultFlatSettings();
    assert(flatToPresetString(def) == "minecraft:bedrock,2*minecraft:dirt,minecraft:grass_block;minecraft:plains");
    assert(flatFromPresetString(flatToPresetString(def)) == def);

    auto const& presets = flatPresets();
    assert(presets.size() == 9);
    assert(flatToPresetString(presets[1].settings)
           == "minecraft:bedrock,230*minecraft:stone,5*minecraft:dirt,minecraft:grass_block;minecraft:windswept_hills");
    assert(presets[2].settings.layers.back() == (FlatLayer{"minecraft:water", 90}));
    for (auto const& p : presets) assert(flatFromPresetString(flatToPresetString(p.settings)) == p.settings);

    // Parsing rules: no namespace -> minecraft, N clamped to >= 0, trailing commas dropped, bad biome keeps plains,
    // any bad layer or no layers -> the default; the total height is capped at Java's 4064.
    FlatWorldSettings a = flatFromPresetString("bedrock,3*stone,-4*dirt,;not a biome");
    assert(a.layers.size() == 3 && a.layers[1] == (FlatLayer{"minecraft:stone", 3}) && a.layers[2].height == 0);
    assert(a.biome == "minecraft:plains");
    assert(flatFromPresetString("minecraft:Stone") == def);       // upper case is not an identifier
    assert(flatFromPresetString("x*minecraft:stone") == def);     // bad count
    assert(flatFromPresetString("") == def);
    FlatWorldSettings big = flatFromPresetString("4000*stone,100*dirt,glass;minecraft:desert");
    assert(big.layers.size() == 2 && big.layers[1].height == 64 && big.biome == "minecraft:desert");

    // Bedrock FlatWorldLayers JSON (same shape as Bedrock's own level.dat).
    assert(flatToBedrockJson(def)
           == "{\"biome_id\":1,\"block_layers\":[{\"block_name\":\"minecraft:bedrock\",\"count\":1},"
              "{\"block_name\":\"minecraft:dirt\",\"count\":2},{\"block_name\":\"minecraft:grass_block\",\"count\":1}],"
              "\"encoding_version\":6,\"preset_id\":null,\"structure_options\":null,\"world_version\":\"version.post_1_18\"}");
    std::string const snowy = flatToBedrockJson(presets[4].settings);
    assert(snowy.find("\"biome_id\":12") != std::string::npos && snowy.find("minecraft:snow_layer") != std::string::npos);
    assert(flatToBedrockJson(FlatWorldSettings{}).find("{\"block_name\":\"minecraft:air\",\"count\":1}") != std::string::npos);
    assert(flatLayerNameKey("minecraft:water") == "item.minecraft.water_bucket");
    assert(tr(flatLayerNameKey("minecraft:grass_block")) == "Grass Block");
    assert(flatFallbackName("minecraft:red_sand") == "Red Sand");

    // Router flow: Create New World > World > Superflat > Customize > Remove Layer (top) > Done > Create.
    JavaUIConfig    cfg = JavaUIConfig::defaults();
    RakNetPinger    pinger;
    NewWorldOptions created;
    bool            didCreate = false;
    MenuCallbacks   cbs;
    cbs.onCreateWorld = [&](NewWorldOptions const& o) {
        created   = o;
        didCreate = true;
    };
    MenuRouter      router(cfg, pinger, std::move(cbs));
    LiveMenuContext ctx;
    PointerInput    ptr{-1.0f, -1.0f};
    auto frame = [&](MockRenderer& r) { router.render(r, 640.0f, 360.0f, ptr, ctx, 1.0); assert(r.clipDepth == 0); };

    router.openScreen(MenuScreenId::CreateWorld);
    { MockRenderer r; frame(r); assert(clickLabel(router, r, "World", ctx, 1.0)); }
    { MockRenderer r; frame(r); assert(clickLabel(router, r, "World Type: Default", ctx, 1.0)); }
    { MockRenderer r; frame(r); assert(clickLabel(router, r, "Customize", ctx, 1.0)); }
    assert(router.currentScreen() == MenuScreenId::FlatCustomize);
    {
        MockRenderer r;
        frame(r);
        bool top = false, bottom = false;
        for (auto const& t : r.texts) {
            top    = top || t == "Top - 1";
            bottom = bottom || t == "Bottom - 1";
        }
        assert(top && bottom);
        // Click the first layer row (Grass Block, top), then Remove Layer.
        assert(clickLabel(router, r, "Grass Block", ctx, 1.0));
    }
    { MockRenderer r; frame(r); assert(clickLabel(router, r, "Remove Layer", ctx, 1.0)); }
    {
        MockRenderer r;
        frame(r);
        bool sawGrass = false;
        for (auto const& t : r.texts) sawGrass = sawGrass || t == "Grass Block";
        assert(!sawGrass);
        assert(clickLabel(router, r, "Done", ctx, 1.0));
    }
    assert(router.currentScreen() == MenuScreenId::CreateWorld);
    { MockRenderer r; frame(r); assert(clickLabel(router, r, "Create New World", ctx, 1.0)); }
    assert(didCreate && created.worldType == NewWorldType::Superflat);
    assert(flatToPresetString(created.flat) == "minecraft:bedrock,2*minecraft:dirt;minecraft:plains");

    // Presets: picking Desert fills the share box; Use Preset replaces the layers; Esc / Cancel keep them.
    router.openScreen(MenuScreenId::CreateWorld);
    { MockRenderer r; frame(r); clickLabel(router, r, "World", ctx, 2.0); }
    { MockRenderer r; frame(r); clickLabel(router, r, "World Type: Default", ctx, 2.0); }
    { MockRenderer r; frame(r); clickLabel(router, r, "Customize", ctx, 2.0); }
    { MockRenderer r; frame(r); assert(clickLabel(router, r, "Presets", ctx, 2.0)); }
    assert(router.currentScreen() == MenuScreenId::FlatPresets);
    { MockRenderer r; frame(r); assert(clickLabel(router, r, "Desert", ctx, 2.0)); }
    { MockRenderer r; frame(r); assert(clickLabel(router, r, "Use Preset", ctx, 2.0)); }
    assert(router.currentScreen() == MenuScreenId::FlatCustomize);
    { MockRenderer r; frame(r); bool sand = false; for (auto const& t : r.texts) sand = sand || t == "Sand"; assert(sand); }
    router.onKeyDown(0x1B, false, 2.0, ctx);
    assert(router.currentScreen() == MenuScreenId::CreateWorld); // Esc = Cancel: Desert not applied
    { MockRenderer r; frame(r); clickLabel(router, r, "Create New World", ctx, 2.0); }
    assert(created.flat == defaultFlatSettings());
}

void testResourcePacks() {
    setUiLang(UiLang::En);
    // Bedrock's own global_resource_packs.json layout (tabs, blank lines, optional subpack).
    std::string const bedrockFile =
        "[\n\t\n\t{\n\t\t\"pack_id\" : \"7D01DA0E-b366-4caf-ace1-5a3448536c7f\",\n\t\t\"subpack\" : \"Night Sky\",\n"
        "\t\t\"version\" : [ 1, 10, 1 ]\n\t},\n\t\n\t{\n\t\t\"pack_id\" : \"e0073324-4d8c-4b01-a874-6eff6f3ace48\",\n"
        "\t\t\"version\" : [ 1, 0, 0 ]\n\t}\n]\n";
    auto const refs = parseGlobalPacksJson(bedrockFile);
    assert(refs.size() == 2);
    assert((refs[0] == GlobalPackRef{"7d01da0e-b366-4caf-ace1-5a3448536c7f", {1, 10, 1}, "Night Sky"}));
    assert((refs[1] == GlobalPackRef{"e0073324-4d8c-4b01-a874-6eff6f3ace48", {1, 0, 0}, ""}));
    assert(parseGlobalPacksJson("[]").empty());
    assert(parseGlobalPacksJson("not json").empty());
    assert(parseGlobalPacksJson("[{\"version\":[1,0,0]}, {\"pack_id\":\"abc\",\"extra\":{\"a\":[1,true,null]}}]").size() == 1);

    // Writing gives the same text Bedrock writes, and reads back; the fixed Default entry is never written.
    PackInfo night{"7d01da0e-b366-4caf-ace1-5a3448536c7f", {1, 10, 1}, "Night Sky", "Night", "", "", false};
    PackInfo other{"e0073324-4d8c-4b01-a874-6eff6f3ace48", {1, 0, 0}, "", "Other", "", "", false};
    PackInfo def;
    def.fixed = true;
    std::string expected = bedrockFile;
    expected.replace(expected.find("7D01DA0E"), 8, "7d01da0e"); // ids are written lower-case
    assert(globalPacksToJson({night, other, def}) == expected);
    assert(globalPacksToJson({def}) == "[]\n");
    assert(parseGlobalPacksJson(globalPacksToJson({night, other})) == refs);

    // World list info line (Java LevelSummary#createInfo after the game mode) from Bedrock level.dat values.
    {
        assert(WorldScanner::formatBedrockVersion({1, 26, 60, 5, 0}) == "1.26.60");
        assert(WorldScanner::formatBedrockVersion({1, 26}).empty());
        LocalWorldEntry e;
        assert(WorldScanner::infoSuffix(e).empty());
        e.commands = true;
        e.version  = "1.26.60";
        assert(WorldScanner::infoSuffix(e) == ", Commands, Version: 1.26.60");
        e.experimental = true;
        assert(WorldScanner::infoSuffix(e) == ", Commands, \xC2\xA7" "eExperimental\xC2\xA7" "r, Version: 1.26.60");
    }

    // Startup drop: Bedrock leaves out packs it did not know yet; JavaUI puts back the ones known now.
    {
        GlobalPackRef const ra{"aaaa", {1, 0, 0}, ""}, rb{"bbbb", {1, 10, 1}, "Sub"}, rc{"cccc", {2, 0, 0}, ""};
        std::set<std::string> const known{"aaaa", "bbbb", "cccc"};
        // All dropped -> all back, in the saved order with subpacks.
        assert((restoreDroppedGlobalPacks({ra, rb, rc}, {}, known) == std::vector<GlobalPackRef>{ra, rb, rc}));
        // Middle dropped -> put back in place.
        assert((restoreDroppedGlobalPacks({ra, rb, rc}, {ra, rc}, known) == std::vector<GlobalPackRef>{ra, rb, rc}));
        // A dropped pack that is still unknown (deleted) stays out; if none is known, nothing to do.
        assert((restoreDroppedGlobalPacks({ra, rb, rc}, {ra}, {"aaaa", "cccc"}) == std::vector<GlobalPackRef>{ra, rc}));
        assert(!restoreDroppedGlobalPacks({ra, rb}, {ra}, {"aaaa"}).has_value());
        // Same list, reordered, or a pack added elsewhere: not a startup drop.
        assert(!restoreDroppedGlobalPacks({ra, rb}, {ra, rb}, known).has_value());
        assert(!restoreDroppedGlobalPacks({ra, rb, rc}, {rc, ra}, known).has_value());
        assert(!restoreDroppedGlobalPacks({ra, rb, rc}, {ra, GlobalPackRef{"dddd", {1, 0, 0}, ""}}, known).has_value());
        assert(!restoreDroppedGlobalPacks({}, {}, known).has_value());
    }

    // Java PackSelectionModel: select / unselect insert at the top of the other list; Default stays at the bottom.
    PackInfo a{"aaaa", {1, 0, 0}, "", "Alpha", "first pack", "", false};
    PackInfo b{"bbbb", {1, 0, 0}, "", "Beta", "§ecolour", "", false};
    PackInfo c{"cccc", {2, 0, 0}, "", "Gamma", "", "", false};
    PackSelection sel{{a, b}, {c, def}};
    assert(!sel.canMoveDown(0) && !sel.canMoveUp(0)); // only Default below, which is fixed
    assert(!sel.unselect(1));                          // Default cannot be removed
    assert(sel.select(1));                             // Beta to the top of Selected
    assert(sel.selected[0].uuid == "bbbb" && sel.selected[1].uuid == "cccc" && sel.selected[2].fixed);
    assert(sel.canMoveDown(0) && sel.moveDown(0) && sel.selected[0].uuid == "cccc");
    assert(!sel.canMoveDown(1));
    assert(sel.unselect(0) && sel.available[0].uuid == "cccc" && sel.available[1].uuid == "aaaa");
    assert(sel.activePacks().size() == 1 && sel.activePacks()[0].uuid == "bbbb");
    assert(packMatchesSearch(a, "  ") && packMatchesSearch(a, "ALP") && packMatchesSearch(a, "first") && !packMatchesSearch(a, "beta"));
    assert(packDisplayText("pack.name", "fallback") == "fallback" && packDisplayText("Real", "x") == "Real");

    // Router: Options > Resource Packs... asks for the lists; selecting Alpha's icon and Done applies [Alpha, Gamma].
    JavaUIConfig          cfg = JavaUIConfig::defaults();
    RakNetPinger          pinger;
    int                   requests = 0;
    int                   applies  = 0;
    std::vector<PackInfo> applied;
    MenuCallbacks         cbs;
    PriorityProfiles saved;
    cbs.onSavePriority = [&](PriorityProfiles profiles) { saved = std::move(profiles); };
    cbs.onRequestPacks = [&]() { ++requests; };
    cbs.onApplyPacks   = [&](std::vector<PackInfo> const& p) {
        ++applies;
        applied = p;
    };
    MenuRouter      router(cfg, pinger, std::move(cbs));
    LiveMenuContext ctx;
    PointerInput    ptr{-1.0f, -1.0f};
    auto frame = [&](MockRenderer& r) { router.render(r, 640.0f, 360.0f, ptr, ctx, 1.0); assert(r.clipDepth == 0); };

    router.openScreen(MenuScreenId::Title);
    router.openScreen(MenuScreenId::OptionsHub);
    { MockRenderer r; frame(r); assert(clickLabel(router, r, "Resource Packs...", ctx, 1.0)); }
    assert(router.currentScreen() == MenuScreenId::ResourcePacks && requests == 1);
    router.setPackLists(PackSelection{{a, b}, {c, def}});
    {
        MockRenderer r;
        frame(r);
        bool sawDefault = false, sawAvail = false, sawSel = false;
        for (auto const& t : r.texts) {
            sawDefault = sawDefault || t == "Default";
            sawAvail   = sawAvail || t == "Available";
            sawSel     = sawSel || t == "Selected";
        }
        assert(sawDefault && sawAvail && sawSel);
    }
    // 640 wide: Available spans x 105..305; its first pack icon is at (109, 53) after the 13px list title.
    router.onMouseDown(120.0f, 60.0f, 0, 1.0, ctx);
    {
        MockRenderer r;
        frame(r);
        assert(clickLabel(router, r, "Done", ctx, 1.0));
    }
    assert(applies == 1 && applied.size() == 2 && applied[0].uuid == "aaaa" && applied[1].uuid == "cccc");
    assert(router.currentScreen() == MenuScreenId::OptionsHub);

    // Unchanged lists apply nothing (Esc commits like Done); a click beside the icon only selects the row.
    { MockRenderer r; frame(r); clickLabel(router, r, "Resource Packs...", ctx, 2.0); }
    router.setPackLists(PackSelection{{a, b}, {c, def}});
    { MockRenderer r; frame(r); }
    router.onMouseDown(200.0f, 60.0f, 0, 2.0, ctx);
    router.onKeyDown(0x1B, false, 2.0, ctx);
    assert(applies == 1 && router.currentScreen() == MenuScreenId::OptionsHub);

    // Selected list: unselect (left half) moves Gamma back to Available.
    { MockRenderer r; frame(r); clickLabel(router, r, "Resource Packs...", ctx, 3.0); }
    router.setPackLists(PackSelection{{a, b}, {c, def}});
    { MockRenderer r; frame(r); }
    router.onMouseDown(339.0f + 4.0f, 60.0f, 0, 3.0, ctx);
    router.onKeyDown(0x1B, false, 3.0, ctx);
    assert(applies == 2 && applied.empty());

    // In a world the screen opens too. Without live reload (no PackPriorityOverride) Java's header row says the
    // change applies after leaving the world; with it, no notice.
    ctx.inWorld = true;
    router.openScreen(MenuScreenId::OptionsHub);
    { MockRenderer r; frame(r); assert(clickLabel(router, r, "Resource Packs...", ctx, 4.0)); }
    assert(router.currentScreen() == MenuScreenId::ResourcePacks && requests == 4);
    auto sawNotice = [&]() {
        MockRenderer r;
        frame(r);
        for (auto const& t : r.texts) {
            if (t == "Changes apply after you leave the world") return true;
        }
        return false;
    };
    ctx.packLiveReload = false;
    assert(sawNotice());
    ctx.packLiveReload = true;
    assert(!sawNotice());
    ctx.inWorld = false;
    ctx.packLiveReload = false;
    assert(!sawNotice());
    PriorityProfiles pages;
    pages.pages.push_back(PriorityProfile{"", PackSelection{{a}, {}}});
    pages.pages.push_back(PriorityProfile{"test.world", PackSelection{{b}, {}}});
    router.setPackLists(PackSelection{{a,b}, {c,def}}, pages);
    auto press = [&](char const* label) {
        MockRenderer r;
        frame(r);
        assert(clickLabel(router, r, label, ctx, 5.0));
    };
    press("Global Resources");
    press("PPO: Common");
    { MockRenderer r; frame(r); }
    router.onMouseDown(120.f, 60.f, 0, 5.0, ctx);
    press("PPO: test.world");
    press("Done");
    assert(saved.pages.size() == 2 && saved.pages[0].packs.selected.empty());
    assert(saved.pages[1].packs.selected.at(0) == b);
    assert(applies == 2); // Only the two earlier Bedrock edits applied.
    // The screen opens again on the page it was left on; a page that is gone falls back to PPO's common one.
    auto reopen = [&](PriorityProfiles const& with) {
        press("Resource Packs...");
        router.setPackLists(PackSelection{{a, b}, {c, def}}, with);
    };
    auto shows = [&](char const* label) {
        MockRenderer r;
        frame(r);
        return std::any_of(r.texts.begin(), r.texts.end(), [&](auto const& t) { return t == label; });
    };
    assert(cfg.lastPackPage.empty()); // the last press went round to Bedrock's global packs
    reopen(pages);
    assert(shows("Global Resources"));
    press("Global Resources");
    press("PPO: Common");
    press("Done");
    assert(cfg.lastPackPage == "ppo:test.world" && JavaUIConfig::parseJson(cfg.toJson()).lastPackPage == "ppo:test.world");
    reopen(pages);
    assert(shows("PPO: test.world"));
    press("Done");
    assert(applies == 2);
    PriorityProfiles common;
    common.pages.push_back(PriorityProfile{"", PackSelection{{a}, {}}});
    reopen(common);
    assert(shows("PPO: Common"));
    press("PPO: Common");
    assert(shows("Global Resources") && cfg.lastPackPage.empty());
    press("Done");
    reopen(common);
    assert(shows("Global Resources"));
    press("Done");
    cfg.lastPackPage = "ppo";
    reopen({});
    press("Done");
    assert(applies == 2);
    // A world with packs of its own opens on that page, and the common page says that it is not used there.
    pages.active = 1;
    ctx.inWorld = true;
    reopen(pages);
    assert(shows("PPO: test.world"));
    press("PPO: test.world");
    press("Global Resources");
    assert(shows("PPO: Common") && shows("\"test.world\" has its own packs, so this page is not used here"));
    press("Done");
    ctx.inWorld = false;
}
bool sawText(MockRenderer const& r, std::string_view text) {
    for (auto const& t : r.texts) {
        if (t == text) return true;
    }
    return false;
}

void testMoreTabAndConnectCancel() {
    setUiLang(UiLang::En);
    // Game rule table: Bedrock names match without case; a rule of another kind or unknown is not offered;
    // the list follows Java's category order.
    assert(findGameRuleSpec("KEEPINVENTORY") && findGameRuleSpec("keepinventory")->labelKey == "gamerule.keepInventory");
    assert(!findGameRuleSpec("codebuilder") && !findGameRuleSpec("locatorbar"));
    GameRuleValue const keep{"keepinventory", GameRuleKind::Bool, false, 0};
    GameRuleValue const tick{"randomtickspeed", GameRuleKind::Int, false, 1};
    GameRuleValue const pvp{"pvp", GameRuleKind::Bool, true, 0};
    GameRuleValue const edu{"codebuilder", GameRuleKind::Bool, false, 0};
    GameRuleValue const wrongKind{"falldamage", GameRuleKind::Int, false, 1};
    auto const shown = displayableGameRules({tick, edu, pvp, wrongKind, keep});
    assert(shown.size() == 3 && shown[0].name == "keepinventory" && shown[1].name == "pvp" && shown[2].name == "randomtickspeed");
    GameRuleSpec const& tickSpec  = *findGameRuleSpec("randomTickSpeed");
    GameRuleSpec const& sleepSpec = *findGameRuleSpec("playersSleepingPercentage");
    assert(parseGameRuleInt("3", tickSpec) == 3 && parseGameRuleInt("0", tickSpec) == 0);
    assert(!parseGameRuleInt("", tickSpec) && !parseGameRuleInt("-1", tickSpec) && !parseGameRuleInt("3x", tickSpec));
    assert(!parseGameRuleInt(" 3", tickSpec) && !parseGameRuleInt("99999999999", tickSpec) && !parseGameRuleInt("-", tickSpec));
    assert(parseGameRuleInt("100", sleepSpec) == 100 && !parseGameRuleInt("101", sleepSpec));
    GameRuleValue keepOn = keep;
    keepOn.boolVal       = true;
    assert((changedGameRules({keep, pvp}, {keepOn, pvp}) == std::vector<GameRuleValue>{keepOn}));
    assert((applyGameRuleOverrides({keep, pvp}, {keepOn}) == std::vector<GameRuleValue>{keepOn, pvp}));

    JavaUIConfig    cfg = JavaUIConfig::defaults();
    RakNetPinger    pinger;
    NewWorldOptions created;
    int             ruleRequests = 0, dataRequests = 0, cancels = 0;
    MenuCallbacks   cbs;
    cbs.onCreateWorld      = [&](NewWorldOptions const& o) { created = o; };
    cbs.onRequestGameRules = [&]() { ++ruleRequests; };
    cbs.onRequestDataPacks = [&]() { ++dataRequests; };
    cbs.onCancelJoin       = [&]() { ++cancels; };
    MenuRouter      router(cfg, pinger, std::move(cbs));
    LiveMenuContext ctx;
    PointerInput    ptr{-1.0f, -1.0f};
    auto frame = [&](MockRenderer& r) { router.render(r, 640.0f, 360.0f, ptr, ctx, 1.0); assert(r.clipDepth == 0); };

    // More tab: Game Rules, Data Packs, then Bedrock's own settings (Experiments is not offered).
    router.openScreen(MenuScreenId::CreateWorld);
    { MockRenderer r; frame(r); assert(clickLabel(router, r, "More", ctx, 1.0)); }
    {
        MockRenderer r;
        frame(r);
        assert(sawText(r, "Game Rules") && sawText(r, "Data Packs") && sawText(r, "Bedrock World Settings...") && !sawText(r, "Experiments"));
        assert(clickLabel(router, r, "Game Rules", ctx, 1.0));
    }
    assert(router.currentScreen() == MenuScreenId::GameRules && ruleRequests == 1);
    router.setGameRuleDefaults({tick, edu, pvp, keep});
    {
        MockRenderer r;
        frame(r);
        assert(sawText(r, "Edit Game Rules") && sawText(r, "Player") && sawText(r, "World Updates"));
        assert(sawText(r, "Keep inventory after death") && sawText(r, "Random tick speed rate") && !sawText(r, "codebuilder"));
        assert(clickLabel(router, r, "OFF", ctx, 1.0)); // keepInventory (the first rule) -> ON
    }
    // Integer rule: invalid text turns the box red and disables Done; a valid value enables it again.
    { MockRenderer r; frame(r); assert(clickLabel(router, r, "1", ctx, 1.0)); }
    router.onKeyDown(0x08, false, 1.0, ctx);
    router.onCharInput('x');
    { MockRenderer r; frame(r); assert(clickLabel(router, r, "Done", ctx, 1.0)); }
    assert(router.currentScreen() == MenuScreenId::GameRules);
    { MockRenderer r; frame(r); assert(clickLabel(router, r, "x", ctx, 1.0)); }
    router.onKeyDown(0x08, false, 1.0, ctx);
    router.onCharInput('3');
    { MockRenderer r; frame(r); assert(clickLabel(router, r, "Done", ctx, 1.0)); }
    assert(router.currentScreen() == MenuScreenId::CreateWorld);

    // Cancel and Esc leave the rules as they were; reopening shows the kept values.
    { MockRenderer r; frame(r); assert(clickLabel(router, r, "Game Rules", ctx, 1.0)); }
    router.setGameRuleDefaults({tick, edu, pvp, keep});
    { MockRenderer r; frame(r); assert(!sawText(r, "OFF") && sawText(r, "3")); assert(clickLabel(router, r, "ON", ctx, 1.0)); }
    router.onKeyDown(0x1B, false, 1.0, ctx);
    assert(router.currentScreen() == MenuScreenId::CreateWorld && ruleRequests == 2);

    // Data Packs: every behavior pack starts in Available; Alpha's icon selects it; Done keeps it.
    PackInfo a{"aaaa", {1, 0, 0}, "", "Alpha", "first pack", "", false};
    PackInfo b{"bbbb", {1, 0, 0}, "", "Beta", "", "", false};
    PackInfo def;
    def.fixed = true;
    { MockRenderer r; frame(r); assert(clickLabel(router, r, "Data Packs", ctx, 1.0)); }
    assert(router.currentScreen() == MenuScreenId::DataPacks && dataRequests == 1);
    router.setPackLists(PackSelection{{a, b}, {def}});
    {
        MockRenderer r;
        frame(r);
        assert(sawText(r, "Select Data Packs") && sawText(r, "Default") && !sawText(r, "Changes apply after you leave the world"));
    }
    router.onMouseDown(120.0f, 60.0f, 0, 1.0, ctx);
    { MockRenderer r; frame(r); assert(clickLabel(router, r, "Done", ctx, 1.0)); }
    assert(router.currentScreen() == MenuScreenId::CreateWorld);
    // Reopened, the chosen pack is listed as selected again (Esc commits like Done).
    { MockRenderer r; frame(r); clickLabel(router, r, "Data Packs", ctx, 1.0); }
    router.setPackLists(PackSelection{{a, b}, {def}});
    { MockRenderer r; frame(r); }
    router.onKeyDown(0x1B, false, 1.0, ctx);
    assert(router.currentScreen() == MenuScreenId::CreateWorld && dataRequests == 2);
    { MockRenderer r; frame(r); assert(clickLabel(router, r, "Create New World", ctx, 1.0)); }
    assert(created.gameRules.size() == 2);
    assert(created.gameRules[0].name == "keepinventory" && created.gameRules[0].boolVal);
    assert(created.gameRules[1].name == "randomtickspeed" && created.gameRules[1].intVal == 3);
    assert(created.dataPacks.size() == 1 && created.dataPacks[0].uuid == "aaaa");

    // Rules that could not be read: a notice, and Done stays disabled.
    router.openScreen(MenuScreenId::CreateWorld);
    { MockRenderer r; frame(r); clickLabel(router, r, "More", ctx, 1.0); }
    { MockRenderer r; frame(r); clickLabel(router, r, "Game Rules", ctx, 1.0); }
    router.setGameRuleDefaults({});
    {
        MockRenderer r;
        frame(r);
        assert(sawText(r, "Game rules could not be read from Bedrock"));
        clickLabel(router, r, "Done", ctx, 1.0);
    }
    assert(router.currentScreen() == MenuScreenId::GameRules);

    // Each rule reserves four GUI pixels before the control (left edge 383 at width 640).
    router.openScreen(MenuScreenId::CreateWorld);
    { MockRenderer r; frame(r); clickLabel(router, r, "More", ctx, 1.0); }
    { MockRenderer r; frame(r); clickLabel(router, r, "Game Rules", ctx, 1.0); }
    router.setGameRuleDefaults({GameRuleValue{"tntExplosionDropDecay", GameRuleKind::Bool, false, 0}});
    {
        MockRenderer r;
        frame(r);
        int lines = 0;
        for (size_t i = 0; i < r.texts.size(); ++i) {
            if (r.textRects[i].x0 != 212.0f) continue;
            assert(r.textRects[i].x1 <= 379.0f);
            assert(r.textRects[i].x0 + r.measureText(r.texts[i], 1.0f) <= 379.0f);
            ++lines;
        }
        assert(lines == 2);
    }
    router.openScreen(MenuScreenId::Disconnect);
    { MockRenderer r; frame(r); assert(clickLabel(router, r, "Back to Server List", ctx, 1.0)); }
    assert(router.currentScreen() == MenuScreenId::Servers);
    router.openScreen(MenuScreenId::CreateWorld);
    router.showCreateBusy(0.5);
    { MockRenderer r; frame(r); assert(sawText(r, tr("javaui.createWorld.busy"))); }
    { MockRenderer r; router.render(r, 640, 360, ptr, ctx, 4.0); assert(!sawText(r, tr("javaui.createWorld.busy"))); }

    // Java ConnectScreen: Cancel (200x20) at height / 4 + 132 while joining a server; none for a local world or
    // once the player is in the world.
    router.openScreen(MenuScreenId::Loading);
    ctx.loadingKind = LoadingContextKind::Server;
    {
        MockRenderer r;
        frame(r);
        bool found = false;
        for (size_t i = 0; i < r.texts.size(); ++i) {
            if (r.texts[i] != "Cancel") continue;
            found = true;
            assert(r.textRects[i].x0 >= 220.0f && r.textRects[i].x1 <= 420.0f && r.textRects[i].y0 >= 222.0f && r.textRects[i].y1 <= 242.0f);
        }
        assert(found);
        assert(clickLabel(router, r, "Cancel", ctx, 1.0));
    }
    assert(cancels == 1);
    ctx.inWorld = true;
    { MockRenderer r; frame(r); assert(!sawText(r, "Cancel")); }
    ctx.inWorld     = false;
    ctx.loadingKind = LoadingContextKind::World;
    { MockRenderer r; frame(r); assert(!sawText(r, "Cancel")); }
}

// Strict UTF-8 check: every byte belongs to one well-formed sequence, so no line was cut inside a character.
bool isValidUtf8(std::string_view s) {
    for (size_t i = 0; i < s.size();) {
        unsigned char const c = static_cast<unsigned char>(s[i]);
        size_t              n = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 0;
        if (n == 0 || i + n > s.size()) return false;
        for (size_t k = 1; k < n; ++k) {
            if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80) return false;
        }
        i += n;
    }
    return true;
}

void testLineWrapping() {
    MockRenderer      wr; // 6px per byte: ASCII = 6px, a CJK character (3 bytes) = 18px, an emoji (4 bytes) = 24px
    std::string const section = "\xC2\xA7";

    // Drops the zero-width "§x" codes; with `breaks` also the space / newline a line break consumes.
    auto strip = [&](std::string const& s, bool breaks) {
        std::string out;
        for (size_t i = 0; i < s.size(); ++i) {
            if (s.compare(i, section.size(), section) == 0 && i + section.size() < s.size()) {
                i += section.size();
            } else if (!breaks || (s[i] != ' ' && s[i] != '\n' && s[i] != '\r')) {
                out.push_back(s[i]);
            }
        }
        return out;
    };
    // Every line is well-formed UTF-8, fits, never ends with a "§" or a "§x" code cut off from its character,
    // and the lines show the whole text.
    auto checkLines = [&](std::vector<std::string> const& lines, std::string const& text, float maxWidth) {
        std::string shown;
        for (auto const& line : lines) {
            assert(isValidUtf8(line));
            assert(!line.empty());
            assert(line.size() < 2 || line.compare(line.size() - 2, 2, section) != 0);
            assert(line.size() < 3 || line.compare(line.size() - 3, 2, section) != 0);
            assert(wr.measureText(strip(line, false), 1.0f) <= maxWidth);
            shown += strip(line, true);
        }
        assert(shown == strip(text, true));
    };

    // The game rule label that overflowed its row: no spaces, so it is cut between characters.
    std::string const label      = "TNT爆発時にブロックがドロップアイテムを落とさない可能性";
    auto const        labelLines = splitFormattedLines(wr, label, 126.0f); // "TNT" + 6 CJK characters = 21 bytes
    checkLines(labelLines, label, 126.0f);
    assert(labelLines.size() == 4);
    assert(labelLines[0] == "TNT爆発時にブロ" && labelLines[1] == "ックがドロップ");
    assert(labelLines[2] == "アイテムを落と" && labelLines[3] == "さない可能性");

    // A width that is not a multiple of the character width, and 4-byte characters.
    std::string const cjk      = "あいうえおかきくけこさしすせそたちつてと"; // 20 characters = 360px
    auto const        cjkLines = splitFormattedLines(wr, cjk, 100.0f);         // 5 characters (90px) fit, 6 (108px) do not
    checkLines(cjkLines, cjk, 100.0f);
    assert(cjkLines.size() == 4 && cjkLines[0] == "あいうえお" && cjkLines[3] == "たちつてと");
    std::string const emoji      = "\xF0\x9F\x98\x80\xF0\x9F\x98\x81\xF0\x9F\x98\x82";
    auto const        emojiLines = splitFormattedLines(wr, emoji, 42.0f); // one emoji (24px) fits, two do not
    checkLines(emojiLines, emoji, 42.0f);
    assert(emojiLines.size() == 3);

    // Spaces still break first: before a long run, and the last piece keeps taking the words after it.
    std::string const leadText = "x あいうえお";
    auto const        lead     = splitFormattedLines(wr, leadText, 54.0f); // 9 bytes
    checkLines(lead, leadText, 54.0f);
    assert(lead.size() == 3 && lead[0] == "x" && lead[1] == "あいう" && lead[2] == "えお");
    std::string const trailText = "あいうえお x";
    auto const        trail     = splitFormattedLines(wr, trailText, 54.0f);
    checkLines(trail, trailText, 54.0f);
    assert(trail.size() == 2 && trail[0] == "あいう" && trail[1] == "えお x");
    std::string const twoParas = "あいうえ\nかきくけ";
    auto const        paras    = splitFormattedLines(wr, twoParas, 36.0f);
    checkLines(paras, twoParas, 36.0f);
    assert(paras.size() == 4 && paras[0] == "あい" && paras[1] == "うえ" && paras[2] == "かき" && paras[3] == "くけ");

    // "§x" is zero width, stays with the character after it and carries onto every cut line, like Java.
    std::string const styled      = section + "cあいう" + section + "lえお";
    auto const        styledLines = splitFormattedLines(wr, styled, 36.0f);
    checkLines(styledLines, styled, 36.0f);
    assert(styledLines.size() == 3);
    assert(styledLines[0] == section + "cあい");
    assert(styledLines[1] == section + "cう" + section + "lえ");
    assert(styledLines[2] == section + "c" + section + "lお");
    auto const bound = splitFormattedLines(wr, "あい" + section + "lう", 36.0f); // "§l" fits on line 1 but belongs to う
    assert(bound.size() == 2 && bound[0] == "あい" && bound[1] == section + "lう");

    // English keeps breaking after spaces, exactly as before.
    auto const english = splitFormattedLines(wr, "aaa bbb ccc", 42.0f);
    assert(english.size() == 2 && english[0] == "aaa bbb" && english[1] == "ccc");
    auto const red = splitFormattedLines(wr, section + "caaa bbb", 24.0f);
    assert(red.size() == 2 && red[0] == section + "caaa" && red[1] == section + "cbbb");
    assert(splitFormattedLines(wr, "a  b", 60.0f) == std::vector<std::string>{"a  b"});
    auto const longWord = splitFormattedLines(wr, "aaaaaaaa", 24.0f); // no space at all: cut as well
    assert(longWord.size() == 2 && longWord[0] == "aaaa" && longWord[1] == "aaaa");

    // A single character wider than maxWidth still gets a line of its own: no infinite loop, nothing broken.
    auto const huge = splitFormattedLines(wr, "あいう", 10.0f);
    assert(huge.size() == 3 && huge[0] == "あ" && huge[1] == "い" && huge[2] == "う");
    // A word that ends in a format code only ("§r") must not read past the end while being cut.
    {
        MockRenderer r;
        auto const lines = splitFormattedLines(r, "あいう\xC2\xA7" "r", 20.0f);
        assert(!lines.empty());
    }
}
void testTitleSettingsIcons() {
    setUiLang(UiLang::En);
    // Title: the language and accessibility icons ask for their own page of Bedrock's settings, and Options'
    // "Vanilla Settings..." for its entry page. Each hands the screen to Bedrock (vanilla bypass) and, once that
    // page is left, the screen the button was on is reopened.
    JavaUIConfig                     cfg = JavaUIConfig::defaults();
    RakNetPinger                     pinger;
    std::vector<VanillaSettingsPage> opened;
    MenuCallbacks                    cbs;
    cbs.onOpenVanillaSettings = [&](VanillaSettingsPage page) { opened.push_back(page); };
    MenuRouter      router(cfg, pinger, std::move(cbs));
    MockRenderer    r;
    LiveMenuContext ctx;
    PointerInput    ptr{-1.0f, -1.0f};

    // 640x360: l = h / 4 + 48 = 138; the Options / Quit row is at l + 84 = 222, the icons at (w / 2 - 124) and
    // (w / 2 + 104), 20x20.
    router.openScreen(MenuScreenId::Title);
    router.render(r, 640.0f, 360.0f, ptr, ctx, 1.0);
    assert(router.onMouseDown(206.0f, 232.0f, 0, 1.1, ctx));
    assert((opened == std::vector<VanillaSettingsPage>{VanillaSettingsPage::Language}));
    assert(router.isVanillaBypass() && router.currentScreen() == MenuScreenId::None && !router.isOpen());
    // Back from Bedrock's page: JavaUI's title again.
    router.setVanillaBypass(false);
    assert(router.restoreScreenAfterBypass());
    assert(router.currentScreen() == MenuScreenId::Title && !router.isVanillaBypass());

    router.render(r, 640.0f, 360.0f, ptr, ctx, 2.0);
    assert(router.onMouseDown(434.0f, 232.0f, 0, 2.1, ctx));
    assert((opened
            == std::vector<VanillaSettingsPage>{VanillaSettingsPage::Language, VanillaSettingsPage::Accessibility}));
    assert(router.isVanillaBypass());
    router.setVanillaBypass(false);
    assert(router.restoreScreenAfterBypass() && router.currentScreen() == MenuScreenId::Title);
    // Without a hand-over there is nothing to restore.
    assert(!router.restoreScreenAfterBypass() && router.currentScreen() == MenuScreenId::Title);

    // Options > "Vanilla Settings...": Bedrock's settings entry, then back to the options screen.
    router.openScreen(MenuScreenId::OptionsHub);
    router.render(r, 640.0f, 360.0f, ptr, ctx, 3.0);
    assert(clickLabel(router, r, "Vanilla Settings...", ctx, 3.1));
    assert(opened.size() == 3 && opened.back() == VanillaSettingsPage::Default);
    assert(router.isVanillaBypass());
    router.setVanillaBypass(false);
    assert(router.restoreScreenAfterBypass() && router.currentScreen() == MenuScreenId::OptionsHub);
}


void testReviewFixes() {
    setUiLang(UiLang::En);
    // config.json: a UTF-8 BOM is accepted; text that does not parse is reported (the caller keeps the file).
    bool ok = false;
    auto withBom = JavaUIConfig::parseJson("\xEF\xBB\xBF{\"enabled\": false}", &ok);
    assert(ok && !withBom.enabled);
    auto broken = JavaUIConfig::parseJson("{\"enabled\": false,,}", &ok);
    assert(!ok && broken.enabled == JavaUIConfig::defaults().enabled);
    JavaUIConfig::parseJson("{}", &ok);
    assert(ok);

    // global_resource_packs.json: deep nesting is rejected without recursing without bound; a BOM is accepted.
    std::string deep = "[{\"pack_id\":\"a\",\"x\":" + std::string(5000, '[') + std::string(5000, ']') + "}]";
    assert(parseGlobalPacksJson(deep).empty());
    assert(parseGlobalPacksJson("\xEF\xBB\xBF[{\"pack_id\":\"abc\",\"version\":[1,0,0]}]").size() == 1);

    JavaUIConfig  cfg = JavaUIConfig::defaults();
    RakNetPinger  pinger;
    int           launches = 0;
    MenuCallbacks cbs;
    cbs.onLaunchWorld = [&](LocalWorldEntry const&) { ++launches; };
    MenuRouter      router(cfg, pinger, std::move(cbs));
    LiveMenuContext ctx;
    PointerInput    ptr{-1.0f, -1.0f};
    auto frame = [&](MockRenderer& r) { router.render(r, 640.0f, 360.0f, ptr, ctx, 1.0); };

    // World list: a search that hides the selected world clears the selection, so Play cannot start it.
    std::vector<LocalWorldEntry> worlds(2);
    worlds[0].levelId = "aaaa"; worlds[0].name = "Alpha";
    worlds[1].levelId = "bbbb"; worlds[1].name = "Beta";
    router.openScreen(MenuScreenId::Worlds);
    router.setWorlds(worlds);
    { MockRenderer r; frame(r); assert(clickLabel(router, r, "Alpha", ctx, 1.0)); }

    // Rows longer than the list end in "..." and stay inside the row; short ones are not touched.
    {
        auto longWorlds            = worlds;
        longWorlds[0].name         = std::string(30, 'N') + "\xE4\xB8\x96\xE7\x95\x8C" + std::string(30, 'n');
        longWorlds[0].levelId      = std::string(80, 'i');
        longWorlds[0].commands     = true;
        longWorlds[0].experimental = true;
        longWorlds[0].version      = "1.26.71";
        router.setWorlds(longWorlds);
        MockRenderer r;
        frame(r);
        auto rowText = [&](std::string_view start) {
            for (size_t i = 0; i < r.texts.size(); ++i) {
                if (r.texts[i].starts_with(start)) {
                    assert(r.measureText(r.texts[i], 1.0f) <= r.textRects[i].width());
                    return r.texts[i];
                }
            }
            return std::string();
        };
        assert(rowText("NNN").ends_with("...") && rowText("iii").ends_with("..."));
        assert(rowText("Beta") == "Beta");
        router.setWorlds(worlds);
    }
    {
        MockRenderer r; // 6 per byte
        assert(clampWithEllipsis(r, "abcdef", 36.0f) == "abcdef");
        assert(clampWithEllipsis(r, "abcdefg", 36.0f) == "abc...");
        assert(clampWithEllipsis(r, "a\xE4\xB8\x96" "b", 24.0f) == "a..."); // not in the middle of a character
        assert(clampWithEllipsis(r, "ab\xC2\xA7" "ecd", 24.0f) == "ab\xC2\xA7" "ecd"); // codes take no width
        std::string const cut = clampWithEllipsis(r, "ab\xC2\xA7" "ecdefgh", 30.0f);
        assert(cut == "ab\xC2\xA7" "e...");
        assert(clampWithEllipsis(r, "abcdef", 6.0f) == "...");
    }
    for (char c : std::string("zzz")) {
        MockRenderer r;
        frame(r);
        router.onMouseDown(320.0f, 31.0f, 0, 1.5, ctx); // the search box
        router.onCharInput(c);
    }
    { MockRenderer r; frame(r); clickLabel(router, r, "Play Selected World", ctx, 2.0); }
    assert(launches == 0);

    // Disconnected screen: Esc goes where its button goes (the server list).
    router.openScreen(MenuScreenId::Disconnect);
    router.onKeyDown(0x1B, false, 3.0, ctx);
    assert(router.currentScreen() == MenuScreenId::Servers);
}

void testDeleteAndCreateGuards() {
    setUiLang(UiLang::En);
    JavaUIConfig cfg = JavaUIConfig::defaults();
    cfg.servers      = {SavedServer{"One", "one.test", 19132}, SavedServer{"One", "one.test", 19132}, SavedServer{"Two", "two.test", 19132}};
    RakNetPinger  pinger;
    int           saves = 0, creates = 0;
    MenuCallbacks cbs;
    cbs.onConfigChanged = [&] { ++saves; };
    cbs.onCreateWorld   = [&](NewWorldOptions const&) { ++creates; };
    MenuRouter      router(cfg, pinger, std::move(cbs));
    LiveMenuContext ctx;
    auto frame = [&](double now) {
        MockRenderer r;
        router.render(r, 640.0f, 360.0f, PointerInput{-1.0f, -1.0f}, ctx, now);
        return r;
    };
    auto shows = [](MockRenderer const& r, std::string_view text) {
        return std::find(r.texts.begin(), r.texts.end(), text) != r.texts.end();
    };
    constexpr auto kQuestion = "Are you sure you want to remove this server?";
    router.openScreen(MenuScreenId::Servers);
    assert(clickLabel(router, frame(1.0), "One", ctx, 1.0)); // the first of two equal entries
    // Delete only asks; Cancel, Esc and leaving the screen keep the entry.
    assert(clickLabel(router, frame(2.0), "Delete", ctx, 2.0));
    auto asked = frame(2.1);
    assert(cfg.servers.size() == 3 && saves == 0 && shows(asked, kQuestion));
    assert(shows(asked, "'One' will be lost forever! (A long time!)"));
    assert(clickLabel(router, asked, "Cancel", ctx, 2.2));
    assert(!shows(frame(2.3), kQuestion));
    assert(clickLabel(router, frame(3.0), "Delete", ctx, 3.0));
    router.onKeyDown(0x1B, false, 3.1, ctx);
    assert(router.currentScreen() == MenuScreenId::Servers && !shows(frame(3.2), kQuestion));
    assert(clickLabel(router, frame(4.0), "Delete", ctx, 4.0));
    router.openScreen(MenuScreenId::Servers);
    assert(!shows(frame(4.1), kQuestion) && saves == 0);
    // Confirmed: one entry goes, also when the button is hit twice before the next frame.
    assert(clickLabel(router, frame(5.0), "Delete", ctx, 5.0));
    auto confirm = frame(5.1);
    assert(clickLabel(router, confirm, "Delete", ctx, 5.1) && clickLabel(router, confirm, "Delete", ctx, 5.1));
    assert(saves == 1 && cfg.servers.size() == 2);
    assert(cfg.servers[0].name == "One" && cfg.servers[1].name == "Two"); // the other equal entry and the rest stay
    auto const reread = JavaUIConfig::parseJson(cfg.toJson());
    assert(reread.removedServers == cfg.removedServers && reread.isServerRemoved(cfg.servers[0])
           && !reread.isServerRemoved(cfg.servers[1]));
    // Nothing is selected afterwards, so another Delete does nothing.
    clickLabel(router, frame(6.0), "Delete", ctx, 6.0);
    assert(!shows(frame(6.1), kQuestion));

    // A double click joins once; a third click is a new first one.
    {
        int  joins = 0, launches = 0;
        MenuCallbacks c;
        c.onConnectServer = [&](SavedServer const&) { ++joins; };
        c.onLaunchWorld   = [&](LocalWorldEntry const&) { ++launches; };
        MenuRouter rows(cfg, pinger, std::move(c));
        auto       show = [&](double t) { MockRenderer r; rows.render(r, 640.0f, 360.0f, {}, ctx, t); return r; };
        rows.openScreen(MenuScreenId::Servers);
        auto list = show(1.0);
        for (double t : {1.0, 1.1, 1.2}) assert(clickLabel(rows, list, "Two", ctx, t));
        assert(joins == 1);
        LocalWorldEntry wa, wb;
        wa.levelId = "a"; wa.name = "Alpha";
        wb.levelId = "b"; wb.name = "Beta";
        rows.setWorlds({wa, wb});
        rows.openScreen(MenuScreenId::Worlds);
        assert(clickLabel(rows, show(2.0), "Alpha", ctx, 2.0));
        rows.setWorlds({wb, wa}); // refreshed in another order: the selection follows its world
        auto worlds = show(3.0);
        for (double t : {3.0, 3.1, 3.2}) assert(clickLabel(rows, worlds, "Alpha", ctx, t));
        assert(launches == 1);
        // A refused creation comes back from the loading screen with the options kept.
        rows.openScreen(MenuScreenId::CreateWorld);
        rows.openScreen(MenuScreenId::Loading);
        rows.showCreateBusy(4.0);
        assert(rows.currentScreen() == MenuScreenId::CreateWorld);
    }

    // Create New World: one request however fast the clicks come, and again after the game refused it.
    router.openScreen(MenuScreenId::CreateWorld);
    auto create = frame(10.0);
    assert(clickLabel(router, create, "Create New World", ctx, 10.0) && clickLabel(router, create, "Create New World", ctx, 10.0));
    clickLabel(router, frame(10.5), "Create New World", ctx, 10.5);
    assert(creates == 1);
    router.showCreateBusy(10.6);
    clickLabel(router, frame(10.7), "Create New World", ctx, 10.7);
    assert(creates == 2);
    clickLabel(router, frame(14.0), "Create New World", ctx, 14.0); // no answer at all: not locked for good
    assert(creates == 3);
}

void testTransitionCover() {
    auto coveredFor = [](double fps) {
        TransitionCover c;
        double          t = 100.0;
        int             frames = 0;
        while (frames < 100000 && c.cover(t)) { ++frames; t += 1.0 / fps; }
        assert(frames < 100000 && c.justExpired());
        assert(!c.cover(t) && !c.justExpired()); // stays visible, reported once
        assert(c.cover(t + 1.0));                // a later transition is covered again
        return frames / fps;
    };
    assert(std::abs(coveredFor(240.0) - 1.0) < 0.05);
    assert(std::abs(coveredFor(60.0) - 1.0) < 0.05);
    assert(coveredFor(10.0) > 5.0); // slow frames: the transition itself takes longer, too

    TransitionCover c; // another window is in front for 10 s: nothing is used up, and the limit starts on return
    double          t = 100.0;
    for (int i = 0; i < 600; ++i, t += 1.0 / 60.0) assert(c.cover(t, false));
    int frames = 0;
    while (frames < 1000 && c.cover(t)) { ++frames; t += 1.0 / 60.0; }
    assert(frames > 50 && frames < 70);
}

void testStagedDuplicateReplaced() {
    namespace fs = std::filesystem;
    auto root = fs::temp_directory_path() / ("javaui-dup-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    auto pack = [&](char const* dir, char const* name, char const* version) {
        fs::create_directories(root / "packs" / dir);
        std::ofstream(root / "packs" / dir / "manifest.json")
            << R"({"format_version":2,"header":{"name":")" << name
            << R"(","description":"","uuid":"a1b2c3d4-e5f6-4a7b-8c9d-e0f1a2b3c4d5","version":)" << version
            << R"(,"min_engine_version":[1,20,0]},"modules":[{"type":"resources","uuid":"b1b2c3d4-e5f6-4a7b-8c9d-e0f1a2b3c4d6","version":[1,0,0]}]})";
    };
    auto dirs = [&] {
        int n = 0;
        for (auto const& e : fs::directory_iterator(root / "stage")) n += e.is_directory() ? 1 : 0;
        return n;
    };
    pack("a", "First", "[1,0,0]");
    ppo::ImportOptions o;
    o.srcDir   = root / "packs";
    o.stageDir = root / "stage";
    o.priorityOrder = {"b", "a"};
    pack("b", "Second", "[2,0,0]");
    auto res = ppo::importPacks(o); // b takes a's place: our own copy of a goes
    assert(res.errors.empty() && res.packs.size() == 1 && res.packs[0].source == "b");
    assert(dirs() == 1 && fs::exists(res.packs[0].stagedPath / "manifest.json"));

    // The same again, but a's staged folder holds another pack by now: it stays.
    fs::remove_all(root / "packs" / "b");
    res = ppo::importPacks(o);
    assert(res.packs.size() == 1 && res.packs[0].source == "a");
    auto const foreign = res.packs[0].stagedPath;
    pack("b", "Second", "[2,0,0]");
    {
        std::ofstream(foreign / "manifest.json")
            << R"({"format_version":2,"header":{"name":"Other","description":"","uuid":"c1b2c3d4-e5f6-4a7b-8c9d-e0f1a2b3c4d5","version":[1,0,0],"min_engine_version":[1,20,0]},"modules":[{"type":"resources","uuid":"d1b2c3d4-e5f6-4a7b-8c9d-e0f1a2b3c4d6","version":[1,0,0]}]})";
    }
    res = ppo::importPacks(o);
    assert(fs::exists(foreign / "manifest.json"));
    fs::remove_all(root);
}

void testWorldScanCancellation() {
    namespace fs = std::filesystem;
    auto root = fs::temp_directory_path() /
                ("javaui-scan-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(fs::create_directory(root));
    auto world = root / "sample";
    fs::create_directories(world / "db");
    std::ofstream(world / "level.dat", std::ios::binary) << "12345678";
    std::ofstream(world / "levelname.txt") << "Sample";
    std::ofstream(world / "db" / "data") << "abc";
    std::stop_source cancel;
    cancel.request_stop();
    assert(WorldScanner::scanDirectory(root, cancel.get_token()).empty());
    auto worlds = WorldScanner::scanDirectory(root);
    assert(worlds.size() == 1 && worlds[0].name == "Sample" && worlds[0].sizeBytes == 17);
    fs::remove_all(root);
}

struct FakeControl {
    std::string                               name;
    std::vector<std::shared_ptr<FakeControl>> children;
    bool                                      visible = true;
    std::weak_ptr<FakeControl> parent;
};
struct FakeAccess {
    static auto parent(FakeControl const& c) { return c.parent.lock(); }
    static std::string const& name(FakeControl const& c) { return c.name; }
    static auto const&        children(FakeControl const& c) { return c.children; }
    static bool               isVisible(FakeControl const& c) { return c.visible; }
    static void               setVisible(FakeControl& c, bool on) { c.visible = on; }
};

void testHudControlCache() {
    HudControlCache<FakeControl, FakeAccess> cache;
    HudModuleConfig cfg;
    auto root = std::make_shared<FakeControl>();
    auto add = [&](char const* name) {
        auto node = std::make_shared<FakeControl>();
        node->name = name;
        node->parent = root;
        root->children.push_back(node);
        return node;
    };
    for (auto name : {"mob_effects_renderer", "sidebar", "heart_rend", "armor_rend",
                      "hunger_rend", "bubbles_rend_0", "bubbles_rend_1"}) add(name);
    auto frame = [&](bool enabled = true) {
        int calls = 0;
        cache.apply(root, enabled, cfg, [&](char const* name) -> std::shared_ptr<FakeControl> {
            ++calls;
            for (auto& child : root->children) if (child->name == name) return child;
            return {};
        });
        return calls;
    };
    assert(!JavaUIConfig::parseJson("{}").hud.cacheControls);
    assert(frame() == 7 && frame() == 7);
    cfg.cacheControls = JavaUIConfig::parseJson(R"({"hud":{"cacheControls":true}})").hud.cacheControls;
    assert(frame() == 7 && frame() == 0);
    auto& nodes = root->children;
    assert(!nodes[0]->visible && !nodes[1]->visible && nodes[2]->visible);
    cfg.javaScoreboard = false;
    cfg.javaStatusBars = true;
    assert(frame() == 0 && nodes[1]->visible && !nodes[0]->visible);
    for (size_t i = 2; i < 7; ++i) assert(!nodes[i]->visible);
    assert(frame(false) == 0);
    for (auto& node : nodes) assert(node->visible);
    auto stale = nodes.back();
    nodes.pop_back();
    assert(frame() == 1 && stale->visible);
    auto replacement = add("bubbles_rend_1");
    assert(frame() == 1 && !replacement->visible);
    replacement->name = "other";
    assert(frame(false) == 1 && !replacement->visible);
    std::weak_ptr<FakeControl> expired = nodes.front();
    nodes.erase(nodes.begin());
    assert(expired.expired() && frame() == 2);
    auto oldRoot = root;
    root = std::make_shared<FakeControl>();
    auto boss   = add("boss_health_panel"); // Java's bar has no data yet: Bedrock's stays
    auto effect = add("mob_effects_renderer");
    assert(frame() == 7 && !effect->visible && boss->visible);
    effect->parent.reset();
    cfg.enabled = false;
    assert(frame() == 7 && effect->visible && frame() == 7);
}

void testJoinDialogs() {
    assert(keepJoinResult(MenuScreenId::Disconnect, true));
    assert(keepJoinResult(MenuScreenId::Servers, true));
    assert(!keepJoinResult(MenuScreenId::Loading, true));
    assert(!keepJoinResult(MenuScreenId::Title, true));
    assert(!keepJoinResult(MenuScreenId::Servers, false));
    assert(!keepJoinResult(MenuScreenId::Disconnect, false));
    assert(keepMenuDuringLateTeardown(MenuScreenId::Servers) && keepMenuDuringLateTeardown(MenuScreenId::DirectConnect)
           && keepMenuDuringLateTeardown(MenuScreenId::Title));
    assert(!keepMenuDuringLateTeardown(MenuScreenId::None) && !keepMenuDuringLateTeardown(MenuScreenId::Loading)
           && !keepMenuDuringLateTeardown(MenuScreenId::Pause));
    assert(likelyJoinCancel(10, 9, 5, false));
    assert(!likelyJoinCancel(10, 9, 5, true));
    assert(!likelyJoinCancel(10, 9, 9.5, false));
    assert(!likelyJoinCancel(10, 2, 1, false));
    // A screen that asks something is shown while joining; what only surfaces for a moment stays covered.
    assert(isDialogScreenName("modal_screen") && isDialogScreenName("common.modal_screen") && isDialogScreenName("ip_safety_screen"));
    assert(isDialogScreenName("realms_error_modal_screen") && isDialogScreenName("modal_screen - server_trust"));
    for (char const* other : {"", "start_screen", "toast_screen", "store_data_driven_screen", "ui://./hbui/index.html",
                              "world_convert_modal_progress_screen", "world_loading_progress_screen - joining_multiplayer_external_server"}) {
        assert(!isDialogScreenName(other));
    }

    using Control = std::shared_ptr<FakeControl>;
    auto const make = [](std::string name, std::vector<Control> children = {}) {
        return std::make_shared<FakeControl>(FakeControl{std::move(name), std::move(children)});
    };
    auto const factory = make("popup_dialog_factory");
    auto const off     = make("already_hidden");
    off->visible       = false;
    auto const panel   = make("progress_panel", {make("title"), make("bar")});
    auto const content = make("content", {panel, off, factory});
    auto const back    = make("background");
    auto const root    = make("root", {back, content});

    ProgressPanelHider<FakeControl, FakeAccess> hider;
    assert(!hider.hasPopup(*root) && !hider.hasNewPart(root));
    assert(hider.hide(root) && hider.hide(root));
    // The way to the factory stays open, everything else is gone.
    assert(root->visible && content->visible && factory->visible && !panel->visible && !back->visible);
    assert(!hider.hasPopup(*root) && !hider.hasNewPart(root));

    // The dialog as a child of the factory, and next to it.
    factory->children.push_back(make("anything"));
    assert(hider.hasPopup(*root));
    factory->children.front()->children.push_back(make("middle_button"));
    factory->children.front()->visible = false;
    assert(!hider.hasPopup(*root));
    factory->children.clear();
    content->children.push_back(make("popup_dialog"));
    assert(hider.hasPopup(*root));
    content->children.back() = make("unknown", {make("a"), make("b"), make("c")});
    assert(!hider.hasPopup(*root) && hider.hasNewPart(root));

    // The rest of the screen can stay hidden behind a dialog, wherever Bedrock put it.
    content->children.back() = make("popup_dialog", {make("middle_button")});
    assert(hider.hide(root) && content->children.back()->visible && hider.hasPopup(*root) && !panel->visible && !back->visible);
    content->children.pop_back();

    // Shown again as it was: what Bedrock had hidden itself stays hidden.
    hider.restore(*root);
    assert(panel->visible && back->visible && !off->visible);

    // Another screen starts from scratch, and one without a factory is left alone.
    assert(hider.hide(root));
    auto const second = make("root", {make("x"), make("popup_dialog_factory")});
    assert(!hider.hasNewPart(second) && hider.hide(second) && !hider.hasNewPart(second));
    assert(panel->visible && back->visible && !off->visible);
    hider.restore(*root);
    hider.restore(*second);
    assert(second->children.front()->visible);
    auto const plain = make("root", {make("x")});
    assert(!hider.hide(plain) && plain->children[0]->visible);
}

} // namespace

int main(int argc, char** argv) {
    // Optional, read-only integration fixture: config.json and status.json.
    if (argc == 3) {
        auto read = [](char const* path) {
            std::ifstream file(path, std::ios::binary);
            assert(file);
            return std::string(std::istreambuf_iterator<char>(file), {});
        };
        auto config = read(argv[1]);
        auto status = read(argv[2]);
        auto profiles = javaui::readProfiles(config, status, false);
        assert(!profiles.pages.empty());
        auto& packs = profiles.pages.front().packs;
        auto count = packs.available.size() + packs.selected.size();
        assert(count >= 2);
        while (packs.selected.size() < 2) assert(packs.select(0));
        assert(packs.moveDown(0));
        auto merged = javaui::mergeProfiles(profiles, config);
        assert(merged);
        auto checked = javaui::readProfiles(*merged, status, false);
        assert(checked.pages.front().packs.activePacks() == packs.activePacks());
        std::cout << "PPO fixture round trip: " << count << " packs" << std::endl;
    }
    testConfigDefaultsAndBackwardCompat();
    testThemeAndFormatting();
    testRakNetParsing();
    testTabListLayoutAndRender();
    testTabListJavaRules();
    testHudGeometryAndRender();
    testTooltipLayoutAndRender();
    testJavaScreenRules();
    testOfficialJavaInventoryShortcuts();
    testQuickMoveRules();
    testMenuRouterScreensAndStyleSwitch();
    testTextEditing();
    testFlatWorld();
    testResourcePacks();
    testMoreTabAndConnectCancel();
    testLineWrapping();
    testTitleSettingsIcons();
    testReviewFixes();
    testDeleteAndCreateGuards();
    testTransitionCover();
    testStagedDuplicateReplaced();
    testWorldScanCancellation();
    testHudControlCache();
    testJoinDialogs();
    std::cout << "All JavaUI unit tests passed (24/24 suites)." << std::endl;
    return 0;
}
