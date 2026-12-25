// Host tests for everything in the Android port that does not need the game.
#include "GameData.hpp"
#include "ScreenNames.hpp"
#include "TouchInput.hpp"
#include "Uri.hpp"
#include "core/JavaUIConfig.h"
#include "core/Lang.h"
#include "core/RakNetPinger.h"
#include "ui/MenuRouter.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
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
    CHECK(classifyView("globalpause.globalpause_screen") == ViewKind::Ignored);
    CHECK(classifyView("start.start_screen_background_cubemap") == ViewKind::Ignored);
    CHECK(classifyView("") == ViewKind::Ignored);
    CHECK(classifyView("progress.world_loading_progress_screen") == ViewKind::Other);
    CHECK(classifyView("popup.popup_dialog") == ViewKind::Other);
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
    testUri();
    testTouchQueue();
    testGesture();
    testScale();
    testMenus();
    testServerForm();
    testLayoutFits();
    testGameData();
    if (argc > 1) testPing(static_cast<std::uint16_t>(std::atoi(argv[1])));
#ifndef _WIN32
    testPing(startResponder());
#endif
    std::printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
