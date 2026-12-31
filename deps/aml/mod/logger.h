#pragma once

#include <cstdarg>

class ILogger {
public:
    virtual ~ILogger() = default;
    virtual void ToggleOutput(bool enabled) = 0;
    virtual void SetTag(const char* szTag) = 0;
    virtual void Info(const char* szMessage, ...) = 0;
    virtual void InfoV(const char* szMessage, va_list args) = 0;
    virtual void Warn(const char* szMessage, ...) = 0;
    virtual void WarnV(const char* szMessage, va_list args) = 0;
    virtual void Error(const char* szMessage, ...) = 0;
    virtual void ErrorV(const char* szMessage, va_list args) = 0;
};

extern "C" {
extern __attribute__((visibility("default"))) ILogger* logger;
}
