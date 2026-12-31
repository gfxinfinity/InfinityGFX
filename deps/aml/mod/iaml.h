#pragma once

#include <cstddef>
#include <cstdint>

class IAML {
public:
    virtual ~IAML() = default;
    virtual const char* GetCurrentGame() = 0;
    virtual const char* GetConfigPath() = 0;
    virtual const char* GetDataPath() = 0;
    virtual const char* GetAndroidDataPath() = 0;
    virtual void* GetLib(const char* szLib) = 0;
    virtual uintptr_t GetLibLength(const char* szLib) = 0;
    virtual void* GetSym(void* handle, const char* sym) = 0;
    virtual bool Hook(void* handle, void* fnAddress, void** orgFnAddress = nullptr) = 0;
    virtual bool HookPLT(void* handle, void* fnAddress, void** orgFnAddress = nullptr) = 0;
    virtual int Unprotect(uintptr_t addr, size_t len = sizeof(uintptr_t)) = 0;
    virtual void Write(uintptr_t dest, uintptr_t src, size_t size) = 0;
    virtual void Read(uintptr_t src, uintptr_t dest, size_t size) = 0;
    virtual int PlaceNOP(uintptr_t addr, size_t count = 1) = 0;
    virtual int PlaceJMP(uintptr_t addr, uintptr_t dest) = 0;
    virtual int PlaceRET(uintptr_t addr) = 0;
    virtual const char* GetVersionStr() = 0;
};

extern "C" {
extern __attribute__((visibility("default"))) IAML* aml;
}

#define SET_TO(_var, _val) (*reinterpret_cast<uintptr_t*>(&(_var)) = reinterpret_cast<uintptr_t>(_val))

#define DECL_HOOK(_ret, _name, ...) \
    _ret (*orig_##_name)(__VA_ARGS__) = nullptr; \
    _ret HookOf_##_name(__VA_ARGS__)

#define DECL_HOOKv(_name, ...) \
    void (*orig_##_name)(__VA_ARGS__) = nullptr; \
    void HookOf_##_name(__VA_ARGS__)

#define HOOK(_name, _fnAddr) \
    aml->Hook(reinterpret_cast<void*>(_fnAddr), reinterpret_cast<void*>(&HookOf_##_name), reinterpret_cast<void**>(&orig_##_name))

#define HOOKSYM(_name, _handle, _sym) \
    aml->Hook(aml->GetSym((_handle), (_sym)), reinterpret_cast<void*>(&HookOf_##_name), reinterpret_cast<void**>(&orig_##_name))

#define HOOKPLT(_name, _fnAddr) \
    aml->HookPLT(reinterpret_cast<void*>(_fnAddr), reinterpret_cast<void*>(&HookOf_##_name), reinterpret_cast<void**>(&orig_##_name))
