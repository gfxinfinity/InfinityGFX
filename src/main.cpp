#include <mod/amlmod.h>

#include "generated/embedded_shaders.hpp"

#ifdef __ANDROID__
#include <android/log.h>
#endif

MYMOD("com.infinitygfx.gtasa", "InfinityGFX", "1.0.0", "InfinityGFX Team")

namespace {

void LogInfo(const char* msg) {
    if (logger) {
        logger->Info("%s", msg);
    }
#ifdef __ANDROID__
    else {
        __android_log_print(ANDROID_LOG_INFO, "InfinityGFX", "%s", msg);
    }
#endif
}

}  // namespace

ON_MOD_LOAD() {
    IAML* aml_iface = ResolveAMLInterface();

    LogInfo("========================================");
    LogInfo("InfinityGFX v1.0.0 (arm64-v8a) loaded");
    LogInfo("========================================");

    if (aml_iface) {
        const char* config_path = aml_iface->GetConfigPath();
        const char* data_path = aml_iface->GetDataPath();
        if (logger) {
            logger->Info("AML ConfigPath: %s", config_path ? config_path : "(null)");
            logger->Info("AML DataPath:   %s", data_path ? data_path : "(null)");
        }
    } else if (logger) {
        logger->Warn("AML interface pointer is null; running in standalone log mode");
    }

    // Touch embedded shader table so build-time shader generation is verified.
    (void)igfx::embedded::Find("post/composite.frag");
}
