#include "mod/JavaUIMod.h"
#include "mod/PriorityHost.h"

#include <ll/api/mod/NativeMod.h>
#include <ll/api/mod/RegisterHelper.h>

namespace javaui::mod {

class JavaUIPlugin {
public:
    static JavaUIPlugin& getInstance() {
        static JavaUIPlugin inst;
        return inst;
    }

    JavaUIPlugin() : mSelf(*ll::mod::NativeMod::current()) {}

    [[nodiscard]] ll::mod::NativeMod& getSelf() const { return mSelf; }

    bool load() {
        auto& ui = JavaUIMod::instance();
        return ui.load(mSelf) && priority::load(mSelf, ui.useEmbeddedPpo());
    }
    bool enable() {
        if (!priority::enable()) return false;
        if (JavaUIMod::instance().enable(mSelf)) return true;
        priority::disable();
        return false;
    }
    bool disable() {
        bool ui = JavaUIMod::instance().disable(mSelf);
        return priority::disable() && ui;
    }

private:
    ll::mod::NativeMod& mSelf;
};

} // namespace javaui::mod

LL_REGISTER_MOD(javaui::mod::JavaUIPlugin, javaui::mod::JavaUIPlugin::getInstance());
