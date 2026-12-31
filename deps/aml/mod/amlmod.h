#pragma once

#include "iaml.h"
#include "logger.h"
#include "config.h"

struct ModInfo {
    const char* szGUID;
    const char* szName;
    const char* szVersion;
    const char* szAuthor;

    ModInfo(const char* guid, const char* name, const char* version, const char* author)
        : szGUID(guid), szName(name), szVersion(version), szAuthor(author) {}

    const char* GUID() const { return szGUID; }
    const char* Name() const { return szName; }
    const char* Version() const { return szVersion; }
    const char* Author() const { return szAuthor; }
};

#define AML_EXPORT extern "C" __attribute__((visibility("default")))

extern "C" {
extern __attribute__((visibility("default"))) ModInfo* modinfo;
}

#define MYMOD(_guid, _name, _version, _author) \
    static ModInfo __modinfoLocal(_guid, _name, _version, _author); \
    AML_EXPORT ModInfo* modinfo = &__modinfoLocal; \
    AML_EXPORT IAML* aml = nullptr; \
    AML_EXPORT ILogger* logger = nullptr; \
    AML_EXPORT IConfig* cfg = nullptr; \
    AML_EXPORT ModInfo* __GetModInfo() { return modinfo; }

#define MYMODCFG(_guid, _name, _version, _author) \
    MYMOD(_guid, _name, _version, _author)

#define ON_MOD_PRELOAD() AML_EXPORT void OnModPreLoad()
#define ON_MOD_LOAD() AML_EXPORT void OnModLoad()
#define ON_MOD_UNLOAD() AML_EXPORT void OnModUnload()
#define ON_ALL_MODS_LOAD() AML_EXPORT void OnAllModsLoaded()
