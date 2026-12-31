#pragma once

#include <cstddef>
#include <cstdint>

// Verified against GTASA 2.10 AML 1.2.4 libAML.so (arm64-v8a) _ZTV3AML.
// IMPORTANT: Must NOT declare a virtual destructor (shifts slots 0/1 in Itanium ABI).
class IAML {
public:
    virtual const char* GetCurrentGame() = 0;                                                                   // slot 0
    virtual const char* GetConfigPath() = 0;                                                                    // slot 1
    virtual bool HasMod(const char* szGUID) = 0;                                                                // slot 2
    virtual bool HasModOfVersion(const char* szGUID, const char* szVersion) = 0;                                // slot 3
    virtual uintptr_t GetLib(const char* szLib) = 0;                                                            // slot 4
    virtual void* GetSym(void* handle, const char* sym) = 0;                                                    // slot 5
    virtual void Hook(void* handle, void* fnAddress, void** orgFnAddress = nullptr) = 0;                        // slot 6
    virtual void HookPLT(void* handle, void* fnAddress, void** orgFnAddress = nullptr) = 0;                     // slot 7
    virtual int Unprot(uintptr_t handle, size_t len = sizeof(uintptr_t)) = 0;                                   // slot 8
    virtual void Write(uintptr_t dest, uintptr_t src, size_t size) = 0;                                         // slot 9
    virtual void Read(uintptr_t src, uintptr_t dest, size_t size) = 0;                                          // slot 10
    virtual int PlaceNOP(uintptr_t addr, size_t count = 1) = 0;                                                 // slot 11
    virtual int PlaceJMP(uintptr_t addr, uintptr_t dest) = 0;                                                   // slot 12
    virtual int PlaceRET(uintptr_t addr) = 0;                                                                   // slot 13
    virtual const char* GetDataPath() = 0;                                                                      // slot 14
    virtual const char* GetAndroidDataPath() = 0;                                                               // slot 15
    virtual uintptr_t GetSym(uintptr_t handle, const char* sym) = 0;                                            // slot 16
    virtual size_t GetLibLength(const char* szLib) = 0;                                                         // slot 17
    virtual int Redirect(uintptr_t addr, uintptr_t to) = 0;                                                     // slot 18
    virtual void PlaceBL(uintptr_t addr, uintptr_t dest) = 0;                                                   // slot 19
    virtual void PlaceBLX(uintptr_t addr, uintptr_t dest) = 0;                                                  // slot 20
    virtual uintptr_t PatternScan(const char* pattern, const char* soLib) = 0;                                  // slot 21
    virtual uintptr_t PatternScan(const char* pattern, uintptr_t libStart, size_t scanLen) = 0;                 // slot 22
    virtual void PatchForThumb(bool forThumb) = 0;                                                              // slot 23
    virtual const char* GetFeatures() = 0;                                                                      // slot 24
    virtual void HookVtableFunc(void* ptr, unsigned int funcNum, void* fnAddress, void** orgFnAddress, bool instantiate) = 0; // slot 25
    virtual bool IsGameFaked() = 0;                                                                             // slot 26
    virtual const char* GetRealCurrentGame() = 0;                                                               // slot 27
    virtual void* GetLibHandle(const char* soLib) = 0;                                                          // slot 28
    // Slots 29+ (through slot 45 GetAndroidDataRootPath) omitted; not needed by InfinityGFX.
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
    aml->Hook(reinterpret_cast<void*>(aml->GetSym((_handle), (_sym))), reinterpret_cast<void*>(&HookOf_##_name), reinterpret_cast<void**>(&orig_##_name))

#define HOOKPLT(_name, _fnAddr) \
    aml->HookPLT(reinterpret_cast<void*>(_fnAddr), reinterpret_cast<void*>(&HookOf_##_name), reinterpret_cast<void**>(&orig_##_name))
