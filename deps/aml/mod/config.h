#pragma once

class ConfigEntry {
public:
    virtual ~ConfigEntry() = default;
    virtual const char* GetString() const = 0;
    virtual void SetString(const char* newValue) = 0;
    virtual int GetInt() const = 0;
    virtual void SetInt(int newValue) = 0;
    virtual float GetFloat() const = 0;
    virtual void SetFloat(float newValue) = 0;
    virtual bool GetBool() const = 0;
    virtual void SetBool(bool newValue) = 0;
};

class IConfig {
public:
    virtual ~IConfig() = default;
    virtual ConfigEntry* Bind(const char* szKey, const char* szDefaultValue, const char* szSection = "Settings") = 0;
    virtual ConfigEntry* Bind(const char* szKey, int nDefaultValue, const char* szSection = "Settings") = 0;
    virtual ConfigEntry* Bind(const char* szKey, float fDefaultValue, const char* szSection = "Settings") = 0;
    virtual ConfigEntry* Bind(const char* szKey, bool bDefaultValue, const char* szSection = "Settings") = 0;
    virtual void ClearLast() = 0;
    virtual void Save() = 0;
};

extern "C" {
extern __attribute__((visibility("default"))) IConfig* cfg;
}
