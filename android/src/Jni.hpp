#pragma once

#include <jni.h>

namespace javaui::android {

// JNIEnv for the current thread; attaches (and detaches again) a thread the VM does not know yet.
class Env {
public:
    explicit Env(JavaVM* vm) : mVm(vm) {
        if (!vm) return;
        if (vm->GetEnv(reinterpret_cast<void**>(&mEnv), JNI_VERSION_1_6) == JNI_EDETACHED) {
            mAttached = vm->AttachCurrentThread(&mEnv, nullptr) == JNI_OK;
            if (!mAttached) mEnv = nullptr;
        }
    }
    ~Env() {
        if (mAttached) mVm->DetachCurrentThread();
    }
    Env(Env const&)            = delete;
    Env& operator=(Env const&) = delete;
    JNIEnv* get() const noexcept { return mEnv; }

private:
    JavaVM* mVm;
    JNIEnv* mEnv      = nullptr;
    bool    mAttached = false;
};

} // namespace javaui::android
