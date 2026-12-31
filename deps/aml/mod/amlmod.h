#pragma once

#include "iaml.h"
#include "logger.h"
#include "config.h"

#if defined(__ANDROID__) || defined(__linux__) || defined(__unix__)
#include <dlfcn.h>
#endif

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

typedef void* (*GetInterfaceFn)(const char*);

#define AML_EXPORT extern "C" __attribute__((visibility("default")))

extern "C" {
extern __attribute__((visibility("default"))) ModInfo* modinfo;
}

inline IAML* ResolveAMLInterface() {
    if (aml) {
        return aml;
    }
#if defined(__ANDROID__) || defined(__linux__) || defined(__unix__)
    GetInterfaceFn get_iface = nullptr;
#ifdef RTLD_DEFAULT
    get_iface = reinterpret_cast<GetInterfaceFn>(dlsym(RTLD_DEFAULT, "GetInterface"));
#endif
    if (!get_iface) {
        void* aml_lib = dlopen("libAML.so", RTLD_LAZY | RTLD_NOLOAD);
        if (aml_lib) {
            get_iface = reinterpret_cast<GetInterfaceFn>(dlsym(aml_lib, "GetInterface"));
        }
    }
    if (get_iface) {
        void* iface = get_iface("AMLInterface");
        if (!iface) {
            iface = get_iface("AML");
        }
        if (iface) {
            aml = static_cast<IAML*>(iface);
        }
    }
#ifdef RTLD_NEXT
    if (!aml) {
        void* sym = dlsym(RTLD_NEXT, "aml");
        if (sym) {
            aml = *static_cast<IAML**>(sym);
        }
    }
#endif
#endif
    return aml;
}

#define MYMOD(_guid, _name, _version, _author) \
    static ModInfo __modinfoLocal(_guid, _name, _version, _author); \
    static ILogger __igfxDefaultLogger; \
    static IConfig __igfxDefaultConfig; \
    AML_EXPORT ModInfo* modinfo = &__modinfoLocal; \
    AML_EXPORT IAML* aml = nullptr; \
    AML_EXPORT ILogger* logger = &__igfxDefaultLogger; \
    AML_EXPORT IConfig* cfg = &__igfxDefaultConfig; \
    AML_EXPORT ModInfo* __GetModInfo() { return modinfo; }

#define MYMODCFG(_guid, _name, _version, _author) \
    MYMOD(_guid, _name, _version, _author)

#define ON_MOD_PRELOAD() AML_EXPORT void OnModPreLoad()
#define ON_MOD_LOAD() AML_EXPORT void OnModLoad()
#define ON_MOD_UNLOAD() AML_EXPORT void OnModUnload()
#define ON_ALL_MODS_LOAD() AML_EXPORT void OnAllModsLoaded()
