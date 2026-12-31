#pragma once

#include <cstdlib>
#include <string>
#include <unordered_map>
#include <utility>

// Non-virtual header-only wrapper: libAML.so 1.2.4 Config is a concrete non-virtual class.
class ConfigEntry {
public:
    ConfigEntry() = default;
    explicit ConfigEntry(std::string val) : value_(std::move(val)) {}

    const char* GetString() const { return value_.c_str(); }
    void SetString(const char* newValue) { value_ = newValue ? newValue : ""; }

    int GetInt() const { return std::atoi(value_.c_str()); }
    void SetInt(int newValue) { value_ = std::to_string(newValue); }

    float GetFloat() const { return static_cast<float>(std::atof(value_.c_str())); }
    void SetFloat(float newValue) { value_ = std::to_string(newValue); }

    bool GetBool() const {
        return value_ == "1" || value_ == "true" || value_ == "True" || value_ == "TRUE";
    }
    void SetBool(bool newValue) { value_ = newValue ? "1" : "0"; }

private:
    std::string value_;
};

class IConfig {
public:
    static inline std::unordered_map<std::string, ConfigEntry>& Entries() {
        static std::unordered_map<std::string, ConfigEntry> map;
        return map;
    }

    ConfigEntry* Bind(const char* szKey, const char* szDefaultValue, const char* szSection = "Settings") {
        std::string full_key = std::string(szSection ? szSection : "Settings") + "." + (szKey ? szKey : "");
        auto& map = Entries();
        auto [it, inserted] = map.try_emplace(full_key, ConfigEntry(szDefaultValue ? szDefaultValue : ""));
        (void)inserted;
        return &it->second;
    }

    ConfigEntry* Bind(const char* szKey, int nDefaultValue, const char* szSection = "Settings") {
        return Bind(szKey, std::to_string(nDefaultValue).c_str(), szSection);
    }

    ConfigEntry* Bind(const char* szKey, float fDefaultValue, const char* szSection = "Settings") {
        return Bind(szKey, std::to_string(fDefaultValue).c_str(), szSection);
    }

    ConfigEntry* Bind(const char* szKey, bool bDefaultValue, const char* szSection = "Settings") {
        return Bind(szKey, bDefaultValue ? "1" : "0", szSection);
    }

    void ClearLast() {}
    void Save() {}
};

extern "C" {
extern __attribute__((visibility("default"))) IConfig* cfg;
}
