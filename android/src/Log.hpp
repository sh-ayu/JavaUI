#pragma once
#include <android/log.h>
#define JAVAUI_LOG(level, ...) __android_log_print(level, "JavaUI", __VA_ARGS__)
