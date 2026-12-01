// PluginStart.cpp
// Lilu plugin entry point for standalone NootedRedOpt
// Copyright (c) 2026 Shahin Sharkar

#include "NootedRedOpt.hpp"

static const char* kNootedRedBundleIds[] = {
    "org.ChefKiss.NootedRed",
    "com.chefkiss.NootedRed"
};

static KernelPatcher::KextInfo kextNootedRed{
    "org.ChefKiss.NootedRed",
    kNootedRedBundleIds,
    arrsize(kNootedRedBundleIds),
    {},
    {},
    KernelPatcher::KextInfo::Unloaded
};

static void onKextLoaded(void* user, KernelPatcher& patcher, size_t id, mach_vm_address_t slide, size_t size) {
    if (id == kextNootedRed.loadIndex) {
        nredOptProcessKext(user, patcher, id, slide, size);
    }
}

static void onPatcherReady(void* user, KernelPatcher& patcher) {
    lilu.onKextLoad(&kextNootedRed, 1, onKextLoaded, user);
}

static void pluginStart() {
    if (checkKernelArgument("-NRedOptOff")) {
        return;
    }

    lilu.onPatcherLoadForce(onPatcherReady, nullptr);
}

PluginConfiguration ADDPR(config) {
    xStringify(PRODUCT_NAME),
    parseModuleVersion(xStringify(MODULE_VERSION)),
    LiluAPI::AllowNormal | LiluAPI::AllowSafeMode | LiluAPI::AllowInstallerRecovery,
    nullptr,
    0,
    nullptr,
    0,
    nullptr,
    0,
    KernelVersion::MountainLion,
    KernelVersion::Tahoe,
    pluginStart
};
