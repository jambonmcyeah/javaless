#pragma once

#include <android/log.h>

// One stable log tag makes the same diagnosis usable on debuggable=false APKs.
#define EXECAPP_INFO(...) __android_log_print(ANDROID_LOG_INFO, "ExecApp", __VA_ARGS__)
#define EXECAPP_ERROR(...) __android_log_print(ANDROID_LOG_ERROR, "ExecApp", __VA_ARGS__)

