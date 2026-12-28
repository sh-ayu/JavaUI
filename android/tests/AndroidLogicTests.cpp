// Host tests for everything in the Android port that does not need the game.
#include "GameData.hpp"
#include "GameIcons.hpp"
#include "GameState.hpp"
#include "JoinInfo.hpp"
#include "JoinCancel.hpp"
#include "LeaveRoute.hpp"
#include "Presence.hpp"
#include "ProgressScreen.hpp"
#include "ResumeWatch.hpp"
#include "SavingEnd.hpp"
#include "ScreenNames.hpp"
#include "TouchInput.hpp"
#include "Uri.hpp"
#include "core/JavaUIConfig.h"
#include "core/Lang.h"
#include "core/RakNetPinger.h"
#include "ui/MenuRouter.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <list>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

using namespace javaui;
using namespace javaui::android;
namespace fs = std::filesystem;

namespace {

int failures = 0, checks = 0;
void check(bool ok, char const* what, int line) {
    ++checks;
    if (!ok) {
        ++failures;
        std::printf("FAILED line %d: %s\n", line, what);
    }
}
#define CHECK(x) check((x), #x, __LINE__)

// Records what a menu draws; buttons are found by their label.
class Recorder final : public ui::IRenderer {
public:
    std::map<std::string, ui::Rect> labels;
    ui::Rect                        bounds{0, 0, 0, 0};
    void fillRect(ui::Rect const& r, ui::Color const&) override { grow(r); }
    void drawBorder(ui::Rect const&, ui::Color const&, float) override {}
    void drawText(ui::Rect const& r, std::string_view t, ui::Color const&, float, ui::TextAlign, bool) override {
        labels[std::string(t)] = r;
    }
    float measureText(std::string_view t, float s) override { return 6.0f * static_cast<float>(t.size()) * s; }
    void  pushClip(ui::Rect const&) override {}
    void  popClip() override {}

private:
    void grow(ui::Rect const& r) {
        bounds.x1 = std::max(bounds.x1, r.x1);
        bounds.y1 = std::max(bounds.y1, r.y1);
    }
};

struct Menu {
    JavaUIConfig                    config = JavaUIConfig::defaults();
    RakNetPinger                    pinger;
    std::vector<std::string>        calls;
    ui::LiveMenuContext             ctx;
    std::unique_ptr<ui::MenuRouter> router;
    double                          t = 100.0;
    float                           w = 542.0f, h = 244.0f; // Xiaomi 13T: 2712 x 1220 at scale 5

    Menu() {
        ui::MenuCallbacks c;
        c.onLaunchWorld            = [this](LocalWorldEntry const& e) { calls.push_back("launch " + e.levelId); };
        c.onConnectServer          = [this](SavedServer const& s) { calls.push_back("connect " + s.host); };
        c.onResumeGame             = [this] { calls.push_back("resume"); };
        c.onLeaveWorld             = [this] { calls.push_back("leave"); };
        c.onQuitGame               = [this] { calls.push_back("quit"); };
        c.onOpenVanillaUi          = [this] { calls.push_back("vanilla"); };
        c.onOpenVanillaCreateWorld = [this] { calls.push_back("create"); };
        c.onOpenVanillaSettings    = [this](ui::VanillaSettingsPage p) { calls.push_back("settings " + std::to_string(int(p))); };
        c.onEditWorld              = [this](LocalWorldEntry const& e) { calls.push_back("edit " + e.levelId); };
        router                     = std::make_unique<ui::MenuRouter>(config, pinger, c);
        router->setTouchMode(true);
    }
    Recorder draw() {
        Recorder r;
        router->render(r, w, h, {}, ctx, t);
        return r;
    }
    // Taps `dx, dy` away from the centre of the control with this label.
    void tap(std::string_view key, float dx = 0, float dy = 0) {
        auto const r  = draw();
        auto const it = r.labels.find(std::string(tr(key)));
        if (it == r.labels.end()) {
            check(false, std::string(key).c_str(), 0);
            return;
        }
        t += 1.0;
        router->onMouseDown(it->second.centerX() + dx, it->second.centerY() + dy, 0, t, ctx);
    }
    std::string last() const { return calls.empty() ? "" : calls.back(); }
};

void testScreens() {
    CHECK(classifyView("start.start_screen") == ViewKind::Title);
    CHECK(classifyView("start_screen") == ViewKind::Title);
    CHECK(classifyView("pause.pause_screen") == ViewKind::Pause);
    CHECK(classifyView("hud.hud_screen") == ViewKind::Hud);
    CHECK(classifyView("hud_crosshair.hud_crosshair_screen") == ViewKind::Ignored); // or the pause menu gets no touches
    CHECK(classifyView("globalpause.globalpause_screen") == ViewKind::Ignored);
    CHECK(classifyView("start.start_screen_background_cubemap") == ViewKind::Ignored);
    CHECK(classifyView("") == ViewKind::Ignored);
    CHECK(classifyView("progress.world_loading_progress_screen") == ViewKind::Progress);
    CHECK(classifyView("progress.world_saving_progress_screen") == ViewKind::Progress);
    CHECK(classifyView("progress.delete_progress_screen") == ViewKind::Other);
    CHECK(classifyView("store_progress.store_progress_screen") == ViewKind::Other);
    CHECK(classifyView("disconnect.disconnect_screen") == ViewKind::Disconnect);
    CHECK(classifyView("disconnect.realms_disconnect_screen") == ViewKind::Other);
    CHECK(classifyView("popup.popup_dialog") == ViewKind::Other);
}

void testLeaveRoute() {
    LeaveRoute r;
    CHECK(!r.shouldDrop("/play/all", 5.0)); // the player did not leave a world
    r.begin(100.0);
    CHECK(!r.shouldDrop("/main-menu", 100.1)); // the title itself must open
    CHECK(!r.shouldDrop("/player", 100.1));
    CHECK(r.shouldDrop("/play/all?x=1", 100.1));
    CHECK(!r.shouldDrop("/play/all", 100.2)); // only once
    r.stillSaving(100.3);
    CHECK(!r.shouldDrop("/play/all", 100.4)); // saving on does not start it again
    r.begin(200.0);
    r.stillSaving(209.0);
    CHECK(r.shouldDrop("/play", 215.0)); // a long save
    r.begin(300.0);
    CHECK(!r.shouldDrop("/play/all", 311.0));
    r.begin(400.0);
    r.cancel();
    CHECK(!r.shouldDrop("/play/all", 400.1));
}

void testResumeWatch() {
    using Step = ResumeWatch::Step;
    ResumeWatch w;
    CHECK(w.onPauseView(1.0, false) == Step::None); // a normal pause
    w.begin(10.0);
    CHECK(w.onPauseView(10.02, false) == Step::Hide);
    CHECK(w.onPauseView(10.10, false) == Step::Hide);
    CHECK(w.onPauseView(60.0, false) == Step::None); // it closed; paused again later
    CHECK(!w.active());
    CHECK(w.onPauseView(60.02, false) == Step::None);

    w.begin(100.0);
    int given = 0;
    for (int i = 1; i < 200; ++i) given += w.onPauseView(100.0 + i * 0.016, false) == Step::GiveUp;
    CHECK(given == 1); // it stays open: reported once, then Bedrock's screen is on
    w.begin(200.0);
    CHECK(w.onPauseView(200.05, true) == Step::GiveUp); // the game refused
    w.begin(300.0); // the app is in the background for a while
    CHECK(w.onPauseView(300.02, false) == Step::Hide);
    CHECK(w.onPauseView(330.0, false) == Step::None);
}

void testPresence() {
    Presence p;
    CHECK(!p.present(0.1, 0.25)); // no menu yet
    p.mark(10.0);
    CHECK(p.present(10.2, 0.25));
    CHECK(p.present(11.5, 0.25)); // the game stalls right after the first frame: the menu is still on the screen
    p.onUpdate();
    CHECK(p.present(11.5, 0.25)); // it goes on and draws the menu again
    p.mark(11.51);
    for (int i = 0; i < 100; ++i) p.onUpdate();
    CHECK(p.present(11.6, 0.25)); // many updates in a short time alone do not close it
    CHECK(!p.present(11.8, 0.25)); // the game runs without drawing it: closed
    p.mark(20.0);
    p.clear(); // a Bedrock screen was opened or lies on top
    CHECK(!p.present(20.01, 0.25));
    p.mark(21.0);
    CHECK(p.present(21.5, 0.25));
}

void testSavingEnd() {
    SavingEnd s;
    s.begin();
    CHECK(s.onTitleView(1.0)); // Bedrock showed no saving screen at all

    // The title comes first in every frame, the saving screen fades out on top of it.
    s.begin();
    for (int i = 0; i < 60; ++i) s.onSavingView(10.0 + i * 0.016);
    double t      = 11.5; // the first title frame is late
    int    waited = 0;
    for (int i = 0; i < 20; ++i, t += 0.016) {
        if (!s.onTitleView(t)) ++waited;
        s.onSavingView(t);
    }
    CHECK(waited == 20);
    CHECK(std::fabs(s.overlap() - 19 * 0.016) < 1e-6);
    CHECK(!s.onTitleView(t)); // drawn in the frame before
    CHECK(s.onTitleView(t + 0.2));

    // It never goes away: the title comes anyway, so that nobody is stuck.
    s.begin();
    s.onSavingView(19.99);
    bool over = false;
    for (t = 20.0; t < 22.9; t += 0.016) {
        over = over || s.onTitleView(t);
        s.onSavingView(t);
    }
    CHECK(!over);
    CHECK(s.onTitleView(23.1));

    s.begin(); // the next world starts from the beginning
    s.onSavingView(30.0);
    CHECK(!s.onTitleView(30.02));
}

void testJoinCancel() {
    JoinCancel c;
    CHECK(!c.active() && !c.stillJoining(100.0) && c.titleCounts(100.0)); // an ordinary leave is not affected

    // 13T, 2026-12-27: Cancel, the saving screen 0.7 s later, then the title.
    c.begin(39.26);
    CHECK(c.active());
    CHECK(!c.titleCounts(39.30));   // the title from before the join, when Cancel was pressed right away
    CHECK(!c.stillJoining(39.90));
    for (double t = 39.95; t < 60.0; t += 0.1) c.onSavingView(t); // saving may take long
    CHECK(c.titleCounts(60.0));
    CHECK(!c.stillJoining(60.0));
    CHECK(c.stillJoining(61.5)); // the joining screen again: the player was handed to another server
    c.end();
    CHECK(!c.active() && !c.stillJoining(100.0));

    c.begin(10.0); // the join had failed already: the title without a saving screen
    CHECK(!c.titleCounts(11.0) && c.titleCounts(11.6));
    c.begin(20.0); // the game goes on joining
    CHECK(!c.stillJoining(23.9) && c.stillJoining(24.1));

    CHECK(isSavingScreen("progress.world_saving_progress_screen"));
    CHECK(!isSavingScreen("progress.world_loading_progress_screen"));
}

void testJoinInfo() {
    auto const r = parseJoinInfo(R"({"name":"\u00a7bA","protocol":2259,"version":"1.26.70","level":"B","players":7,"maxPlayers":25,"gameType":1})");
    CHECK(r && r->state == ServerPingResult::State::Online);
    CHECK(r && r->motdLine1 == "\xC2\xA7" "bA" && r->motdLine2 == "B" && r->versionName == "1.26.70");
    CHECK(r && r->onlinePlayers == 7 && r->maxPlayers == 25);
    CHECK(!parseJoinInfo("<html>"));
    CHECK(!parseJoinInfo("[1]"));
    CHECK(!parseJoinInfo(R"({"error":"not found"})"));
    CHECK(!parseJoinInfo(R"({"protocol":"x"})"));
    auto const odd = parseJoinInfo(R"({"protocol":1,"name":5,"players":-3,"maxPlayers":1e30})");
    CHECK(odd && odd->motdLine1.empty() && odd->onlinePlayers == 0 && odd->maxPlayers == 1000000000);

    CHECK(httpOkBody("HTTP/1.1 200 OK\r\nA: b\r\n\r\n{\"a\":1}") == "{\"a\":1}");
    CHECK(httpOkBody("HTTP/1.1 200 OK\r\n\r\n7\r\n{\"a\":1}\r\n0\r\n\r\n") == "{\"a\":1}");
    CHECK(!httpOkBody("HTTP/1.1 426 Upgrade\r\n\r\n{}"));
    CHECK(!httpOkBody("HTTP/1.0 200"));
    CHECK(!httpOkBody("\x15\x03\x01"));
    CHECK(!httpOkBody(""));

    CHECK(isHostName("example.net") && !isHostName("192.168.1.2") && !isHostName("[::1]"));
    CHECK(chooseJoinPort(19132, false, true) == 443);    // behind Cloudflare
    CHECK(chooseJoinPort(19132, true, true) == 19132);   // Hive: both answer
    CHECK(chooseJoinPort(19132, false, false) == 19132); // nothing answers: the game says why
}

void testUri() {
    // Ids from real worlds; the game decodes them back (checked by emulating its decoder).
    CHECK(launchWorldQuery("HmkkJ+whP4E=") == "localLevelId=HmkkJ%2BwhP4E%3D");
    CHECK(launchWorldQuery("-AOvae8AOb0=") == "localLevelId=-AOvae8AOb0%3D");
    CHECK(launchWorldQuery("a&b c/%") == "localLevelId=a%26b%20c%2F%25");
    CHECK(editWorldRoute("BvsH9z4jL4k=") == "/edit-world/BvsH9z4jL4k%3D");
    CHECK(connectServerQuery("play.example.net", 19133) == "serverUrl=play.example.net&serverPort=19133");
    CHECK(!connectServerQuery("evil&localLevelId=x", 1));
    CHECK(!connectServerQuery("a=b", 1));
    CHECK(!connectServerQuery("", 1));
    CHECK(!connectServerQuery("host", 0));
}

void testTouchQueue() {
    TouchQueue               q;
    std::vector<TouchSample> s;
    CHECK(!q.offer(kActionDown, 0, 1, 1, false)); // the game's finger...
    CHECK(!q.offer(kActionMove, 0, 2, 2, true));  // ...stays the game's when a menu opens
    CHECK(q.offer(kActionPointerDown, 1, 5, 5, true));
    CHECK(q.offer(kActionMove, 1, 6, 6, false)); // ...and the menu's finger stays ours when it closes
    CHECK(q.offer(kActionMove, 1, 7, 7, false));
    CHECK(q.offer(kActionPointerUp, 1, 8, 8, false));
    CHECK(!q.offer(kActionUp, 0, 3, 3, true));
    q.drain(s);
    CHECK(s.size() == 3 && s[0].action == TouchAction::Down && s[1].x == 7 && s[2].action == TouchAction::Up);
    CHECK(!q.offer(kActionMove, 1, 9, 9, true)); // no longer owned after going up
    // A second finger on the menu is swallowed but does not act.
    CHECK(q.offer(kActionDown, 0, 1, 1, true));
    CHECK(q.offer(kActionPointerDown, 1, 50, 50, true));
    CHECK(q.offer(kActionPointerUp, 1, 50, 50, true));
    CHECK(q.offer(kActionCancel, 0, 1, 1, true));
    q.drain(s);
    CHECK(s.size() == 2 && s[1].action == TouchAction::Cancel);
    CHECK(!q.offer(kActionDown, 99, 0, 0, false));
}

void testGesture() {
    Gesture g;
    g.feed(TouchAction::Down, 100, 100);
    CHECK(g.pressed());
    CHECK(g.feed(TouchAction::Move, 103, 102).scroll == 0.0f);
    auto r = g.feed(TouchAction::Up, 104, 103);
    CHECK(r.tap && r.x == 100 && r.y == 100);
    g.feed(TouchAction::Down, 100, 100);
    CHECK(g.feed(TouchAction::Move, 100, 90).scroll == 0.0f); // slop is not scrolled
    CHECK(!g.pressed());
    CHECK(g.feed(TouchAction::Move, 100, 70).scroll == 20.0f); // finger up = content up
    CHECK(g.feed(TouchAction::Move, 100, 75).scroll == -5.0f);
    CHECK(!g.feed(TouchAction::Up, 100, 100).tap); // back at the start is still a drag
    g.feed(TouchAction::Down, 1, 1);
    g.feed(TouchAction::Cancel, 1, 1);
    CHECK(!g.feed(TouchAction::Up, 1, 1).tap);
}

void testScale() {
    auto const near = [](float a, float b) { return std::abs(a - b) < 0.01f; };
    auto       s    = computeMenuScale(2712.0f / 4, 1220.0f / 4, 4);
    CHECK(near(s.factor, 1.25f) && near(s.width, 542.4f) && near(s.height, 244.0f));
    s = computeMenuScale(1280, 720, 1);
    CHECK(near(s.factor, 3) && near(s.height, 240));
    s = computeMenuScale(300, 200, 1); // too small for Java's minimum: unchanged
    CHECK(near(s.factor, 1) && near(s.width, 300));
    s = computeMenuScale(100, 100, 0);
    CHECK(near(s.factor, 1));
}

void testMenus() {
    LocalWorldEntry w;
    w.levelId = "abc=";
    w.name    = "My World";
    {
        Menu m;
        m.router->openScreen(ui::MenuScreenId::Title);
        auto r = m.draw();
        CHECK(!r.labels.contains(std::string(tr("javaui.menu.vanilla_ui_hint")))); // no F9 on a phone
        m.tap("menu.quit");
        CHECK(m.last() == "quit");
        m.router->setWorlds({w});
        m.tap("menu.singleplayer");
        CHECK(m.router->currentScreen() == ui::MenuScreenId::Worlds);
        m.tap("selectWorld.select"); // nothing selected yet
        CHECK(m.last() == "quit");
        auto const row = m.draw().labels["My World"];
        m.router->onMouseDown(row.x0 + 5, row.y0 + 5, 0, m.t += 1, m.ctx);
        m.tap("selectWorld.delete"); // not offered on Android
        CHECK(m.draw().labels.contains("My World"));
        m.tap("selectWorld.select");
        CHECK(m.last() == "launch abc=");
        m.tap("selectWorld.edit");
        CHECK(m.last() == "edit abc=" && m.router->isVanillaBypass());
        m.router->setVanillaBypass(false);
        CHECK(m.router->restoreScreenAfterBypass() && m.router->currentScreen() == ui::MenuScreenId::Worlds);
        m.tap("selectWorld.create");
        CHECK(m.last() == "create" && m.router->isVanillaBypass());
    }
    {
        Menu m;
        m.router->openScreen(ui::MenuScreenId::Pause);
        m.tap("menu.options");
        CHECK(m.router->currentScreen() == ui::MenuScreenId::OptionsHub);
        auto const r = m.draw();
        CHECK(!r.labels.contains(std::string(tr("options.video")))); // only pages that do something
        m.tap("options.language");
        CHECK(m.last() == "settings 1");
        m.router->setVanillaBypass(false);
        m.router->openScreen(ui::MenuScreenId::Pause);
        m.tap("menu.returnToGame");
        CHECK(m.last() == "resume" && !m.router->isOpen());
    }
    {
        // A finger just outside a button, in the 4-unit gap, still hits the nearer one; far away hits nothing.
        Menu m;
        m.router->openScreen(ui::MenuScreenId::Title);
        m.tap("menu.multiplayer", 0, 10.6f);
        CHECK(m.router->currentScreen() == ui::MenuScreenId::Servers);
        m.router->openScreen(ui::MenuScreenId::Title);
        m.router->onMouseDown(3, 100, 0, m.t += 1, m.ctx);
        CHECK(m.router->currentScreen() == ui::MenuScreenId::Title);
        m.router->setTouchMode(false); // the Windows behaviour is untouched
        m.tap("menu.multiplayer", 0, 10.6f);
        CHECK(m.router->currentScreen() == ui::MenuScreenId::Title);
    }
}

void testServerForm() {
    Menu m;
    m.router->openScreen(ui::MenuScreenId::DirectConnect);
    m.draw();
    CHECK(m.router->focusedFieldRect().has_value());
    CHECK(m.router->onTextInput("play.example.net:19133\n"));
    m.draw();
    m.tap("selectServer.select");
    CHECK(m.last() == "connect play.example.net");
    m.router->openScreen(ui::MenuScreenId::Worlds);
    m.draw();
    CHECK(!m.router->focusedFieldRect().has_value());
    CHECK(!m.router->onTextInput("x")); // no text box, not ours
    // Japanese from an IME arrives as one UTF-8 string.
    m.router->onMouseDown(m.w * 0.5f, 31, 0, m.t += 1, m.ctx);
    CHECK(m.router->onTextInput("\xE6\x97\xA5\xE6\x9C\xAC"));
    CHECK(m.draw().labels.contains("\xE6\x97\xA5\xE6\x9C\xAC") || m.router->focusedFieldRect().has_value());
}

void testLayoutFits() {
    // Every control must be on screen at Java's smallest size, which phones get close to.
    for (auto id : {ui::MenuScreenId::Title, ui::MenuScreenId::Pause, ui::MenuScreenId::Worlds, ui::MenuScreenId::Servers,
                    ui::MenuScreenId::OptionsHub, ui::MenuScreenId::DirectConnect, ui::MenuScreenId::AddServer}) {
        for (auto lang : {UiLang::En, UiLang::Ja}) {
            setUiLang(lang);
            Menu m;
            m.w = 427.0f;
            m.h = 240.0f;
            m.router->openScreen(id);
            for (auto const& [text, rect] : m.draw().labels) {
                if (text.empty()) continue; // an empty box's placeholder
                if (rect.y1 > m.h + 0.5f || rect.x1 > m.w + 0.5f || rect.y0 < -0.5f) {
                    std::printf("screen %d: '%s' at %.0f..%.0f\n", int(id), text.c_str(), rect.y0, rect.y1);
                    check(false, "control outside the screen", __LINE__);
                }
            }
        }
    }
    setUiLang(UiLang::En);
}

// ---- Memory layouts of the game, built by hand --------------------------------------------------------------------

// Bytes with the game's layout; pointers point into other Blobs. 16-byte aligned like the game's allocations.
struct Blob {
    std::vector<std::max_align_t> data;
    std::list<std::string>        texts; // keeps long strings alive
    explicit Blob(std::size_t size) : data(size / sizeof(std::max_align_t) + 1) {}
    std::byte*  at(std::size_t o = 0) { return reinterpret_cast<std::byte*>(data.data()) + o; }
    template <class T>
    void put(std::size_t o, T const& v) { std::memcpy(at(o), &v, sizeof(v)); }
    void ptr(std::size_t o, void const* p) { put(o, p); }
    void vec(std::size_t o, void const* begin, std::size_t bytes) {
        ptr(o, begin);
        ptr(o + 8, static_cast<std::byte const*>(begin) + bytes);
        ptr(o + 16, static_cast<std::byte const*>(begin) + bytes);
    }
    // libc++ std::string
    void str(std::size_t o, std::string const& text) {
        std::memset(at(o), 0, 24);
        if (text.size() <= 22) {
            put(o, static_cast<std::uint8_t>(text.size() << 1));
            std::memcpy(at(o + 1), text.data(), text.size());
        } else {
            put(o, static_cast<std::size_t>((text.size() + 16) | 1));
            put(o + 8, text.size());
            ptr(o + 16, texts.emplace_back(text).data());
        }
    }
};

std::string const kLong = "a name that does not fit into the short form";

void testStrings() {
    Blob        b(64);
    std::string out;
    b.str(0, "hello");
    CHECK(state::readString(b.at(), out) && out == "hello");
    b.str(0, kLong);
    CHECK(state::readString(b.at(), out) && out == kLong);
    b.str(0, "");
    CHECK(state::readString(b.at(), out) && out.empty());
    b.put(0, std::uint8_t{23 << 1}); // more than fits
    CHECK(!state::readString(b.at(), out));
    b.put(0, std::size_t{0x101}); // long form without data
    b.put(8, std::size_t{5});
    CHECK(!state::readString(b.at(), out));
    b.put(8, std::size_t{1} << 40);
    b.ptr(16, kLong.data());
    CHECK(!state::readString(b.at(), out));
}

// A player whose entity has a MobEffectsComponent at packed slot 130 (second page).
struct EffectsWorld {
    static constexpr std::uint32_t kEntity = (3u << 18) | 2050u; // generation 3, second sparse page
    Blob player{0x300}, registry{0x80}, buckets{4 * 8}, nodes{2 * 0x20}, storage{0x80}, sparsePages{16}, sparse{2048 * 4},
        payloadPages{16}, payload{128 * 0x18}, effects{4 * 0xA0};
    EffectsWorld() {
        auto const id = state::componentId("MobEffectsComponent");
        player.ptr(0x10, registry.at());
        player.put(0x18, kEntity);
        registry.vec(0x38, buckets.at(), 4 * 8);
        registry.vec(0x50, nodes.at(), 2 * 0x20);
        for (std::size_t i = 0; i < 4; ++i) buckets.put(i * 8, std::size_t{99});
        buckets.put((id & 3) * 8, std::size_t{1}); // another component first, ours behind it in the same bucket
        nodes.put(0x20, std::size_t{0});
        nodes.put(0x28, id ^ 4u);
        nodes.put(0x00, std::size_t{99});
        nodes.put(0x08, id);
        nodes.ptr(0x10, storage.at());
        storage.vec(0x8, sparsePages.at(), 16);
        sparsePages.ptr(8, sparse.at());
        sparse.put(2 * 4, (3u << 18) | 130u);
        storage.vec(0x50, payloadPages.at(), 16);
        payloadPages.ptr(8, payload.at());
        payload.vec(2 * 0x18, effects.at(), 4 * 0xA0);
        effect(0, 1, 1200, 1, true);  // Speed II
        effect(1, 19, -1, 0, true);   // Poison, endless
        effect(2, 0, 0, 0, true);     // unused slot
        effect(3, 14, 100, 0, false); // Invisibility without an icon
    }
    void effect(std::size_t i, std::uint32_t id, std::int32_t ticks, std::int32_t level, bool visible) {
        effects.put(i * 0xA0, id);
        effects.put(i * 0xA0 + 4, ticks);
        effects.put(i * 0xA0 + 0x20, level);
        effects.put(i * 0xA0 + 0x43, static_cast<std::uint8_t>(visible));
    }
};

void testEffects() {
    EffectsWorld w;
    auto const   fx = state::readEffects(w.player.at());
    CHECK(fx.size() == 2);
    if (fx.size() == 2) {
        CHECK(fx[0].effectId == 1 && fx[0].durationTick == 1200 && fx[0].amplifier == 1 && fx[0].isBeneficial);
        CHECK(fx[1].effectId == 19 && fx[1].durationTick == -1 && !fx[1].isBeneficial);
    }
    w.sparse.put(2 * 4, (4u << 18) | 130u); // the slot belongs to a later entity now
    CHECK(state::readEffects(w.player.at()).empty());
    w.sparse.put(2 * 4, 0xFFFFFFFFu);
    CHECK(state::readEffects(w.player.at()).empty());
    w.sparse.put(2 * 4, (3u << 18) | 5000u); // a page that does not exist
    CHECK(state::readEffects(w.player.at()).empty());
    w.sparse.put(2 * 4, (3u << 18) | 130u);
    w.payload.ptr(2 * 0x18 + 8, w.effects.at(0x50)); // not a whole number of effects
    CHECK(state::readEffects(w.player.at()).empty());
    w.registry.ptr(0x38, nullptr);
    CHECK(state::readEffects(w.player.at()).empty());
    CHECK(state::readEffects(nullptr).empty());
}

void testSidebar() {
    Blob controller(0xB00), lines(2 * 0x40), scoreboard(0x100), node1(0x40), node2(0x40), objective(0x80);
    CHECK(state::readSidebarLines(controller.at()).empty());
    controller.vec(0xA08, lines.at(), 2 * 0x40);
    lines.str(0x00, kLong);
    lines.str(0x20, "42");
    lines.str(0x40, "Steve");
    lines.str(0x60, "-7");
    auto const read = state::readSidebarLines(controller.at());
    CHECK(read.size() == 2 && read[0].name == kLong && read[0].score == 42 && read[1].name == "Steve" && read[1].score == -7);
    CHECK(state::readSidebarLines(nullptr).empty());

    std::string title;
    CHECK(!state::readObjectiveTitle(scoreboard.at(), "sidebar", title));
    scoreboard.ptr(0x20, node1.at());
    node1.ptr(0, node2.at());
    node1.str(0x10, "list");
    node2.str(0x10, "sidebar");
    CHECK(!state::readObjectiveTitle(scoreboard.at(), "sidebar", title)); // the slot shows nothing
    node2.ptr(0x28, objective.at());
    objective.str(0x58, "Kills");
    CHECK(state::readObjectiveTitle(scoreboard.at(), "sidebar", title) && title == "Kills");
}

void testPlayerList() {
    Blob map(0x40), a(0xD0), b(0xD0);
    CHECK(state::readPlayerList(map.at()).empty());
    map.ptr(0x10, a.at());
    map.put(0x18, std::size_t{2});
    a.ptr(0, b.at());
    a.put(0x10, std::uint64_t{0x1});
    a.str(0x38, "zoe");
    b.str(0x38, "Alex");
    b.put(0xC1, std::uint8_t{1});
    auto const p = state::readPlayerList(map.at());
    CHECK(p.size() == 2 && p[0].name == "Alex" && p[0].isHost && p[1].name == "zoe" && !p[1].isHost);
    if (p.size() == 2) CHECK(p[1].defaultSlim && !p[0].defaultSlim && p[1].uuidKey.size() == 32);
    b.ptr(0, a.at()); // a broken, endless list ends
    CHECK(state::readPlayerList(map.at()).size() <= 4096);
    CHECK(state::readPlayerList(nullptr).empty());
}

void testControls() {
    Blob       root(0xC0), panel(0xC0), sidebar(0xC0), children(16), inner(16);
    auto const visible = std::uint16_t{0x001D};
    for (Blob* c : {&root, &panel, &sidebar}) c->put(0x18, visible);
    root.str(0x20, "hud.hud_screen");
    panel.str(0x20, "root_panel");
    sidebar.str(0x20, "sidebar");
    root.vec(0x90, children.at(), 16);
    children.ptr(0, panel.at());
    panel.vec(0x90, inner.at(), 16);
    inner.ptr(0, sidebar.at());
    CHECK(state::findControl(root.at(), "sidebar") == sidebar.at());
    CHECK(state::findControl(root.at(), "nothing") == nullptr);
    state::setControlHidden(sidebar.at(), true);
    CHECK(state::load<std::uint16_t>(sidebar.at(), 0x18) == 0x0011); // only the two visibility bits
    CHECK(state::findControl(root.at(), "sidebar") == sidebar.at()); // still found while we hide it
    state::setControlHidden(panel.at(), true);                       // the player hid the HUD
    CHECK(state::findControl(root.at(), "sidebar") == nullptr);
    state::setControlHidden(sidebar.at(), false);
    CHECK(state::load<std::uint16_t>(sidebar.at(), 0x18) == visible);
    CHECK(state::findControl(nullptr, "x") == nullptr);
    inner.ptr(0, root.at()); // a loop ends
    state::setControlHidden(panel.at(), false);
    CHECK(state::findControl(root.at(), "nothing") == nullptr);
}

void testProgressScreen() {
    // root > [background, content > [icon (hidden by the game), title, panel > bar, factory]]
    Blob root(0xC0), background(0xC0), content(0xC0), icon(0xC0), title(0xC0), panel(0xC0), bar(0xC0), factory(0xC0), dialog(0xC0);
    Blob inRoot(32), inContent(64), inPanel(16), inFactory(16);
    auto const visible = std::uint16_t{0x001D}, hidden = std::uint16_t{0x0011};
    for (Blob* c : {&root, &background, &content, &title, &panel, &bar, &factory, &dialog}) c->put(0x18, visible);
    icon.put(0x18, hidden);
    root.str(0x20, "progress.world_loading_progress_screen");
    background.str(0x20, "background");
    content.str(0x20, "content");
    icon.str(0x20, "mobile_data_icon");
    title.str(0x20, "title_panel_content");
    panel.str(0x20, "world_modal_progress_panel");
    bar.str(0x20, "bar");
    factory.str(0x20, "popup_dialog_factory");
    dialog.str(0x20, "resource_pack_download_server_required");
    root.vec(0x90, inRoot.at(), 32);
    inRoot.ptr(0, background.at());
    inRoot.ptr(16, content.at());
    content.vec(0x90, inContent.at(), 64);
    inContent.ptr(0, icon.at());
    inContent.ptr(16, title.at());
    inContent.ptr(32, panel.at());
    inContent.ptr(48, factory.at());
    panel.vec(0x90, inPanel.at(), 16);
    inPanel.ptr(0, bar.at());
    auto const flags = [](Blob& c) { return state::load<std::uint16_t>(c.at(), 0x18); };

    state::ProgressHider hider;
    CHECK(!state::hasPopup(root.at()));
    title.str(0x20, "popup_dialog");
    CHECK(state::hasPopup(root.at()));
    title.str(0x20, "title");
    CHECK(hider.hide(root.at()));
    CHECK(flags(background) == hidden && flags(title) == hidden && flags(panel) == hidden);
    CHECK(flags(root) == visible && flags(content) == visible && flags(factory) == visible); // a dialog can appear
    title.put(0x18, visible); // the game shows it again
    CHECK(hider.hide(root.at()) && flags(title) == hidden);

    hider.restore(panel.at()); // unrelated view must not discard the original state
    factory.vec(0x90, inFactory.at(), 16);
    inFactory.ptr(0, dialog.at());
    CHECK(state::hasPopup(root.at()));
    hider.restore(root.at());
    CHECK(flags(background) == visible && flags(title) == visible && flags(panel) == visible);
    CHECK(flags(icon) == hidden); // the game's own choice
    CHECK(flags(dialog) == visible);

    // A dialog of unknown name that the factory put next to itself.
    {
        factory.vec(0x90, inFactory.at(), 0);
        state::ProgressHider beside;
        CHECK(beside.hide(root.at()) && !beside.hasNewPart(root.at()));
        Blob more(80), box(0xC0), inBox(48), a(0xC0), b(0xC0), c(0xC0);
        for (Blob* x : {&box, &a, &b, &c}) x->put(0x18, visible), x->str(0x20, "x");
        for (int i = 0; i < 4; ++i) more.ptr(static_cast<std::size_t>(i) * 16, state::load<void*>(inContent.at(), static_cast<std::size_t>(i) * 16));
        more.ptr(64, box.at());
        box.vec(0x90, inBox.at(), 48);
        inBox.ptr(0, a.at());
        inBox.ptr(16, b.at());
        inBox.ptr(32, c.at());
        content.vec(0x90, more.at(), 80);
        CHECK(beside.hasNewPart(root.at()));
        c.str(0x20, "bottom_button");
        CHECK(state::hasPopup(root.at()));
        CHECK(beside.hide(root.at()) && flags(box) == hidden);
        beside.restore(root.at());
        CHECK(flags(box) == visible && flags(icon) == hidden);
        CHECK(state::describeControls(root.at()).size() == 12);
        content.vec(0x90, inContent.at(), 64);
        factory.vec(0x90, inFactory.at(), 16);
    }

    factory.str(0x20, "other"); // no factory: nothing is hidden
    CHECK(!hider.hide(root.at()) && flags(title) == visible);
    CHECK(state::hasPopup(root.at())); // but the dialog is known by its name, too
    CHECK(!hider.hide(nullptr) && !state::hasPopup(nullptr));
    inPanel.ptr(0, root.at()); // a loop ends
    dialog.str(0x20, "x");
    CHECK(!state::hasPopup(root.at()));
}

void testDisconnect() {
    Blob c(0xA40);
    c.str(0x9E0, "disconnectionScreen.cantConnect");
    c.str(0xA10, kLong);
    state::DisconnectTexts t;
    std::string const      title = "disconnectionScreen.cantConnect"; // Blob::str keeps a pointer
    c.str(0x9E0, title);
    CHECK(state::readDisconnect(c.at(), t) && t.title == title && t.message == kLong && !t.accountLink);
    c.put(0xA28, std::uint8_t{1});
    CHECK(state::readDisconnect(c.at(), t) && t.accountLink);
    CHECK(!state::readDisconnect(nullptr, t));

    Menu m;
    m.ctx.disconnectTitle = "Connection Lost";
    m.ctx.disconnectBody  = "Kicked for flying";
    m.router->openScreen(ui::MenuScreenId::Disconnect);
    auto const r = m.draw();
    CHECK(r.labels.contains("Connection Lost") && r.labels.contains("Kicked for flying"));
    m.tap("gui.toMenu");
    CHECK(m.router->currentScreen() == ui::MenuScreenId::Servers);
}

void testLoading() {
    Menu m;
    m.ctx.loadingKind = ui::LoadingContextKind::World;
    m.router->openScreen(ui::MenuScreenId::Loading);
    m.ctx.loadingProgress = 0.5f;
    CHECK(m.draw().labels.contains(std::string(tr("multiplayer.downloadingTerrain"))));
    m.ctx.loadingPreparing = true;
    CHECK(m.draw().labels.contains(std::string(tr("selectWorld.resource_load"))));
    m.ctx.loadingPreparing = false;
    m.ctx.loadingKind      = ui::LoadingContextKind::Server;
    CHECK(!m.draw().labels.contains(std::string(tr("gui.cancel")))); // no callback, no button
}

void testPose() {
    // The pivot stays where it is, and 90 degrees (y down) turn right into down.
    float m[16]{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    auto  const apply = [&](float x, float y, float& ox, float& oy) {
        ox = m[0] * x + m[4] * y + m[12];
        oy = m[1] * x + m[5] * y + m[13];
    };
    auto const near = [](float a, float b) { return std::abs(a - b) < 0.01f; };
    applyPose(m, 100, 50, 90, 2);
    float x, y;
    apply(100, 50, x, y);
    CHECK(near(x, 100) && near(y, 50));
    apply(110, 50, x, y);
    CHECK(near(x, 100) && near(y, 70));
    // On top of a matrix that already moves and scales: that one is applied afterwards.
    float n[16]{2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1, 0, 5, 7, 0, 1};
    std::memcpy(m, n, sizeof(m));
    applyPose(m, 100, 50, 0, 1);
    CHECK(std::equal(m, m + 16, n, near));
    applyPose(m, 10, 10, -20, 1.5f);
    apply(10, 10, x, y);
    CHECK(near(x, 25) && near(y, 27));
}

void write(fs::path const& p, std::string const& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

void testGameData() {
    auto const root = fs::temp_directory_path() / "javaui-android-tests";
    fs::remove_all(root);
    auto const config = root / "com.mojang.minecraftpe/mods/JavaUI/config";
    fs::create_directories(config);
    CHECK(readProfile(config).versionName.empty());
    write(root / "com.mojang.minecraftpe/metadata/profile.json", R"({"versionName":"1.26.71.1","versionIsolation":false})");
    auto profile = readProfile(config);
    CHECK(profile.versionName == "1.26.71.1" && !profile.isolated);
    CHECK(findGameData(profile).empty());

    write(root / "_shared/internal/games/com.mojang/minecraftpe/options.txt", "a:1\r\ngame_language:ja_JP\r\n");
    fs::create_directories(root / "_shared/external/games/com.mojang");
    CHECK(findGameData(profile) == root / "_shared/internal/games/com.mojang");
    CHECK(readGameLanguage(findGameData(profile)) == "ja_JP");
    write(root / "_shared/external/games/com.mojang/minecraftpe/options.txt", "game_language:en_US\n");
    fs::last_write_time(
        root / "_shared/external/games/com.mojang/minecraftpe/options.txt",
        fs::last_write_time(root / "_shared/internal/games/com.mojang/minecraftpe/options.txt") + std::chrono::hours(1)
    );
    CHECK(readGameLanguage(findGameData(profile)) == "en_US"); // the storage in use has the newer options

    profile.isolated = true;
    CHECK(findGameData(profile).empty());
    write(root / "com.mojang.minecraftpe/metadata/profile.json", "not json");
    CHECK(readProfile(config).versionName.empty());

    auto const marker = config / "menu-guard.txt";
    {
        CrashGuard g;
        CHECK(!g.begin(marker));
        g.arm();
        CHECK(fs::exists(marker)); // the game dies here
    }
    {
        CrashGuard g;
        CHECK(g.begin(marker)); // held back once
    }
    {
        CrashGuard g;
        CHECK(!g.begin(marker)); // and tried again after that
        g.arm();
        g.disarm();
        CHECK(!fs::exists(marker));
        g.arm();
        CHECK(!fs::exists(marker));
    }
    fs::remove_all(root);
}

#ifndef _WIN32
// The same answer as scripts/test_ping.py, for running on the phone itself.
std::uint16_t startResponder() {
    int const   sock = socket(AF_INET, SOCK_DGRAM, 0);
    sockaddr_in addr{};
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t len        = sizeof(addr);
    if (bind(sock, reinterpret_cast<sockaddr*>(&addr), len) != 0) return 0;
    getsockname(sock, reinterpret_cast<sockaddr*>(&addr), &len);
    std::thread([sock] {
        for (;;) {
            unsigned char in[64];
            sockaddr_in   peer{};
            socklen_t     peerLen = sizeof(peer);
            if (recvfrom(sock, in, sizeof(in), 0, reinterpret_cast<sockaddr*>(&peer), &peerLen) != 33) continue;
            std::string const text = "MCPE;JavaUI test;800;1.26.71;3;20;1;World;Survival;1;19132;19133;";
            std::string       out("");
            out.append(reinterpret_cast<char*>(in) + 1, 8).append(8, ' ').append(reinterpret_cast<char*>(in) + 9, 16);
            out.push_back(' ');
            out.push_back(static_cast<char>(text.size()));
            out += text;
            sendto(sock, out.data(), out.size(), 0, reinterpret_cast<sockaddr*>(&peer), peerLen);
        }
    }).detach();
    return ntohs(addr.sin_port);
}
#endif

// Pings a real local RakNet responder: on Windows the one given on the command line (scripts/test_ping.py).
// A zip with uncompressed files (method 0), or one that claims another method.
std::string makeZip(std::vector<std::pair<std::string, std::string>> const& files, unsigned method = 0) {
    std::string out, directory;
    auto const  put = [](std::string& s, std::uint32_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) s.push_back(static_cast<char>(v >> (8 * i) & 0xFF));
    };
    for (auto const& [name, data] : files) {
        auto const at = static_cast<std::uint32_t>(out.size()), size = static_cast<std::uint32_t>(data.size());
        auto const nameSize = static_cast<std::uint32_t>(name.size());
        put(out, 0x04034B50, 4), put(out, 0, 4), put(out, method, 2), put(out, 0, 8), put(out, size, 4), put(out, size, 4);
        put(out, nameSize, 2), put(out, 3, 2);
        out += name + "pad" + data; // zipalign's padding is an extra field of the local header only
        put(directory, 0x02014B50, 4), put(directory, 0, 6), put(directory, method, 2), put(directory, 0, 8);
        put(directory, size, 4), put(directory, size, 4), put(directory, nameSize, 2), put(directory, 0, 12), put(directory, at, 4);
        directory += name;
    }
    auto const start = static_cast<std::uint32_t>(out.size());
    out += directory;
    put(out, 0x06054B50, 4), put(out, 0, 8), put(out, static_cast<std::uint32_t>(directory.size()), 4), put(out, start, 4), put(out, 0, 2);
    return out;
}

void testGameIcons() {
    auto const part = parsePart("/a#b/c.png#130,558,24,24,608,582");
    CHECK(part && part->file == "/a#b/c.png" && part->px[0] == 130 && part->px[5] == 582);
    CHECK(part && formatPart(*part) == "/a#b/c.png#130,558,24,24,608,582");
    CHECK(!parsePart("/worlds/x=/world_icon.jpeg") && !parsePart("/a#b/icon.png") && !parsePart("a#1,2,3,4,5"));
    CHECK(!parsePart("a#590,0,24,24,608,582") && !parsePart("a#0,0,0,24,608,582") && !parsePart("a#0,0,1,1,2,2,3"));

    std::istringstream maps("7a-7b r--p 00 fd:05 1  /data/app/~~x==/a b/split_install_pack.apk\n7b-7c r--p 0 0:0 0\n"
                            "7c-7d r--p 00 fd:05 1  /data/app/~~x==/a b/split_install_pack.apk\n7d-7e r-xp 0 0:0 2 /x/lib.so\n");
    auto const packages = packagesInMaps(maps);
    CHECK(packages.size() == 1 && packages[0] == fs::path("/data/app/~~x==/a b/split_install_pack.apk"));

    auto const root = fs::temp_directory_path() / "javaui-android-icons";
    fs::remove_all(root);
    std::string const atlas = R"([{"name":"hbui/menus-atlas-1b.png","width":608,"height":582,"coordinates":{
        "hbui/assets/language@0.5x.icon-1.png":{"x":0,"y":0,"width":12,"height":12},
        "hbui/assets/language-47.png":{"x":130,"y":558,"width":24,"height":24},
        "hbui/assets/accessibility-41.png":{"x":558,"y":130,"width":24,"height":24}}}])";
    std::string const folder = "assets/assets/gui/dist/hbui/";
    std::vector<std::pair<std::string, std::string>> const files{
        {"other.txt", "x"}, {folder + "atlas.json", atlas}, {folder + "menus-atlas-1b.png", "picture"}};
    write(root / "base.apk", makeZip({{"classes.dex", "y"}}));
    write(root / "pack.apk", makeZip(files));
    auto const icons   = loadGameIcons({root / "gone.apk", root / "base.apk", root / "pack.apk"}, root / "cache");
    auto const picture = (root / "cache/menus-atlas-1b.png").generic_string();
    CHECK(icons.language == picture + "#130,558,24,24,608,582");
    CHECK(icons.accessibility == picture + "#558,130,24,24,608,582");
    CHECK(fs::file_size(picture) == 7);

    // Broken or changed packages give no icons, and the menu draws its own.
    write(root / "cut.apk", makeZip(files).substr(0, 300));
    write(root / "packed.apk", makeZip(files, 8));
    write(root / "bad.apk", makeZip({{folder + "atlas.json", "[{\"name\":1},3,{"}}));
    write(root / "empty.apk", "");
    for (char const* name : {"cut.apk", "packed.apk", "bad.apk", "empty.apk"}) {
        CHECK(loadGameIcons({root / name}, root / "cache2").language.empty());
    }
    CHECK(!fs::exists(root / "cache2"));
    fs::remove_all(root);
}

void testPing(std::uint16_t port) {
    RakNetPinger pinger;
    pinger.pingAllAsync({{"local", "127.0.0.1", port}, {"closed", "127.0.0.1", 9}});
    ServerPingResult r;
    for (int i = 0; i < 100 && r.state != ServerPingResult::State::Online; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        r = pinger.getStatus("127.0.0.1", port);
    }
    CHECK(r.state == ServerPingResult::State::Online);
    CHECK(r.motdLine1 == "JavaUI test" && r.onlinePlayers == 3 && r.maxPlayers == 20 && r.latencyMs >= 1);
    for (int i = 0; i < 120 && pinger.getStatus("127.0.0.1", 9).state == ServerPingResult::State::Pinging; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    CHECK(pinger.getStatus("127.0.0.1", 9).state == ServerPingResult::State::Offline);
}

} // namespace

int main(int argc, char** argv) {
    testScreens();
    testLeaveRoute();
    testResumeWatch();
    testSavingEnd();
    testJoinCancel();
    testPresence();
    testJoinInfo();
    testUri();
    testTouchQueue();
    testGesture();
    testScale();
    testMenus();
    testServerForm();
    testLayoutFits();
    testGameData();
    testStrings();
    testEffects();
    testSidebar();
    testPlayerList();
    testControls();
    testProgressScreen();
    testDisconnect();
    testLoading();
    testPose();
    testGameIcons();
    if (argc > 1) testPing(static_cast<std::uint16_t>(std::atoi(argv[1])));
#ifndef _WIN32
    testPing(startResponder());
#endif
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
