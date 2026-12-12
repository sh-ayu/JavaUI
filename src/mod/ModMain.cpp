#include "mod/JavaUIMod.h"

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

    bool load() { return JavaUIMod::instance().load(mSelf); }
    bool enable() { return JavaUIMod::instance().enable(mSelf); }
    bool disable() { return JavaUIMod::instance().disable(mSelf); }

private:
    ll::mod::NativeMod& mSelf;
};

} // namespace javaui::mod

LL_REGISTER_MOD(javaui::mod::JavaUIPlugin, javaui::mod::JavaUIPlugin::getInstance());
