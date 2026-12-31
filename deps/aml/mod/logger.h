#pragma once

#include <cstdarg>
#include <cstdio>

#ifdef __ANDROID__
#include <android/log.h>
#endif

// Non-virtual header-only wrapper: libAML.so 1.2.4 Logger is a concrete non-virtual class.
// Avoids fake vtables and avoids reading `this` fields in case `logger` is bound to libAML.so.
class ILogger {
public:
    static inline const char*& TagStorage() {
        static const char* tag = "InfinityGFX";
        return tag;
    }

    static inline bool& OutputEnabledStorage() {
        static bool enabled = true;
        return enabled;
    }

    void ToggleOutput(bool enabled) {
        OutputEnabledStorage() = enabled;
    }

    void SetTag(const char* szTag) {
        TagStorage() = szTag ? szTag : "InfinityGFX";
    }

    void InfoV(const char* szMessage, va_list args) {
        if (!OutputEnabledStorage() || !szMessage) return;
#ifdef __ANDROID__
        __android_log_vprint(ANDROID_LOG_INFO, TagStorage(), szMessage, args);
#else
        std::fprintf(stdout, "[%s][INFO] ", TagStorage());
        std::vfprintf(stdout, szMessage, args);
        std::fputc('\n', stdout);
#endif
    }

    void WarnV(const char* szMessage, va_list args) {
        if (!OutputEnabledStorage() || !szMessage) return;
#ifdef __ANDROID__
        __android_log_vprint(ANDROID_LOG_WARN, TagStorage(), szMessage, args);
#else
        std::fprintf(stderr, "[%s][WARN] ", TagStorage());
        std::vfprintf(stderr, szMessage, args);
        std::fputc('\n', stderr);
#endif
    }

    void ErrorV(const char* szMessage, va_list args) {
        if (!OutputEnabledStorage() || !szMessage) return;
#ifdef __ANDROID__
        __android_log_vprint(ANDROID_LOG_ERROR, TagStorage(), szMessage, args);
#else
        std::fprintf(stderr, "[%s][ERROR] ", TagStorage());
        std::vfprintf(stderr, szMessage, args);
        std::fputc('\n', stderr);
#endif
    }

    void Info(const char* szMessage, ...) {
        va_list args;
        va_start(args, szMessage);
        InfoV(szMessage, args);
        va_end(args);
    }

    void Warn(const char* szMessage, ...) {
        va_list args;
        va_start(args, szMessage);
        WarnV(szMessage, args);
        va_end(args);
    }

    void Error(const char* szMessage, ...) {
        va_list args;
        va_start(args, szMessage);
        ErrorV(szMessage, args);
        va_end(args);
    }
};

extern "C" {
extern __attribute__((visibility("default"))) ILogger* logger;
}
