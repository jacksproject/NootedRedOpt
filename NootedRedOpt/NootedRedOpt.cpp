// NootedRedOpt.cpp
// Standalone companion kext with opt-in dynamic boot-arg tokens, live writable
// debug.nredopt sysctl control, IPS-to-AMOLED vivid color/contrast/gamma hints,
// fast single-pass boot initialization, extended graphics acceleration patches,
// thermal management hints, and automatic IORegistry property cleanup when tokens
// are removed for AMD Ryzen 7 7730U (0x15E7 / 0x1638) on macOS Tahoe (Darwin 25).
// Copyright (c) 2026 Shahin Sharkar

#include "NootedRedOpt.hpp"

#define super IOService

OSDefineMetaClassAndStructors(NRedOptService, IOService)

static constexpr UInt16 kRenoirGreenSardineId1 = 0x15E7;
static constexpr UInt16 kRenoirGreenSardineId2 = 0x1638;
static constexpr UInt32 kAmdVendorId           = 0x1002;
static constexpr UInt64 kRyzenUmaBudgetMB      = 512ULL;
static constexpr UInt64 kThermalTargetTctlC    = 82ULL;
static constexpr UInt64 kThermalThrottleC      = 92ULL;
static constexpr UInt64 kThermalSustainedW     = 15ULL;
static constexpr UInt64 kAmoledSaturationPct   = 118ULL;
static constexpr UInt64 kAmoledContrastPct     = 108ULL;
static constexpr UInt64 kAmoledGammaTenths     = 23ULL;
static constexpr UInt64 kBatteryIdlePowerMW    = 1800ULL;
static constexpr UInt64 kBatteryTargetTempC    = 68ULL;
static constexpr UInt64 kBatteryMaxFreqCapPct  = 75ULL;
static constexpr UInt64 kGfxShaderQueueDepth   = 4ULL;
static constexpr UInt64 kGfxTileCacheMB        = 256ULL;
static constexpr UInt64 kGfxSdmaBurstKB        = 4096ULL;
static constexpr UInt64 kGfxVcnSliceCount      = 2ULL;
static constexpr IOSelect kOptRefreshAttr      = 'refr';

enum NRedOptFeatureMask : UInt32 {
    kFeatNone          = 0U,
    kFeatSmooth60Hz    = (1U << 0),
    kFeatMetalSafe     = (1U << 1),
    kFeatGfxAccelHints = (1U << 2),
    kFeatPowerHints    = (1U << 3),
    kFeatSleepFix      = (1U << 4),
    kFeatVerboseLogs   = (1U << 5),
    kFeatThermalMgmt   = (1U << 6),
    kFeatFastBoot      = (1U << 7),
    kFeatAmoledColor   = (1U << 8),
    kFeatBatterySave   = (1U << 9),
    kFeatGfxHacks      = (1U << 10),
    kFeatAllFeatures   = kFeatSmooth60Hz | kFeatMetalSafe | kFeatGfxAccelHints | kFeatPowerHints | kFeatSleepFix | kFeatThermalMgmt | kFeatFastBoot | kFeatAmoledColor | kFeatBatterySave | kFeatGfxHacks
};

enum {
    kNRedOptPowerStateOff = 0,
    kNRedOptPowerStateOn  = 1,
    kNRedOptPowerStates   = 2
};

static IOPMPowerState kPowerStates[kNRedOptPowerStates] = {
    { kIOPMPowerStateVersion1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    { kIOPMPowerStateVersion1, kIOPMPowerOn, kIOPMPowerOn, kIOPMPowerOn, 0, 0, 0, 0, 0, 0, 0, 0 }
};

static UInt32 gActiveFeatureMask   = kFeatNone;
static char gActiveProfileName[96] = "disabled";

static bool optSmooth60Hz        = false;
static bool optMetalSafe         = false;
static bool optGfxAccelHints     = false;
static bool optPowerHints        = false;
static bool optSleepFix          = false;
static bool optVerboseLogs       = false;
static bool optThermalMgmt       = false;
static bool optFastBoot          = false;
static bool optAmoledColor       = false;
static bool optBatterySave       = false;
static bool optGfxHacks          = false;
static bool optAppliedTuning     = false;
static bool optAppliedAccel      = false;

static bool optFilterSubVendor   = false;
static UInt16 optTargetSubVendor = 0;
static bool optFilterSubSystem   = false;
static UInt16 optTargetSubSystem = 0;

static UInt32 gMatchedDeviceId   = 0;
static UInt16 gMatchedSubVendor  = 0;
static UInt16 gMatchedSubSystem  = 0;
static UInt64 gDetectedAperture  = 0;
static IOItemCount gConnCount    = 0;
static UInt64 gAccelNodeCount    = 0;
static UInt64 gApplyCount        = 0;
static UInt64 gWakeCount         = 0;
static UInt64 gKextHookHits      = 0;
static UInt64 gFilteredSkips     = 0;
static UInt64 gBootApplyUs       = 0;
static UInt64 gBatterySaveHits   = 0;
static UInt64 gPowerStateChanges = 0;
static UInt64 gGfxHackProfileHits = 0;

static IOPCIDevice* gCachedPci        = nullptr;
static IOFramebuffer* gCachedFb       = nullptr;
static IOService* gCachedAccel        = nullptr;

static IORecursiveLock* gOptLock      = nullptr;
static NRedOptService* gService       = nullptr;

static char gSysctlStatusBuf[760] = "version=1.0.0 profile=disabled mask=0x000 enabled=0 active=0 arch=Renoir/GreenSardine device=0x0000 subsys=0x0000:0x0000 filter_sub=none vram_mb=512 aperture_mb=0 conns=0 accel_nodes=0 thermal=0 fastboot=0 amoled=0 apply_us=0 hooks=0 skipped=0 applies=0 wakes=0";
static bool gSysctlRegistered     = false;

static void syncServiceStatusNode();
static void scheduleAsyncRegistrySync(bool forceReapply);
static void applyFramebufferAndIgpuHints(bool forceReapply);

static inline UInt64 getCurrentTimeMicros() {
    uint64_t abstime = mach_absolute_time();
    uint64_t nanos   = 0;
    absolutetime_to_nanoseconds(abstime, &nanos);
    return nanos / 1000ULL;
}

static const char* amdAsicNameForDevice(UInt32 deviceId) {
    if (deviceId == kRenoirGreenSardineId1 || deviceId == kRenoirGreenSardineId2) {
        return "Renoir/GreenSardine";
    }
    return "AMD-GFX9";
}

static bool asciiEqualCaseInsensitive(const char* a, const char* b) {
    if (a == nullptr || b == nullptr) {
        return false;
    }
    while (*a != '\0' && *b != '\0') {
        char ca = *a;
        char cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca + ('a' - 'A'));
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb + ('a' - 'A'));
        if (ca != cb) {
            return false;
        }
        a++;
        b++;
    }
    return *a == *b;
}

static bool parseHexUInt32(const char* s, UInt32& outVal) {
    if (s == nullptr) {
        return false;
    }
    if (s[0] == '=') {
        s++;
    }
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s += 2;
    }
    if (*s == '\0') {
        return false;
    }

    UInt64 acc = 0;
    bool anyDigit = false;
    while (*s != '\0') {
        char c = *s++;
        UInt32 nibble = 0;
        if (c >= '0' && c <= '9') {
            nibble = static_cast<UInt32>(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            nibble = static_cast<UInt32>(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
            nibble = static_cast<UInt32>(c - 'A' + 10);
        } else {
            return false;
        }
        anyDigit = true;
        acc = (acc << 4) | nibble;
        if (acc > 0xFFFFFFFFULL) {
            return false;
        }
    }

    if (!anyDigit) {
        return false;
    }

    outVal = static_cast<UInt32>(acc & 0xFFFFFFFFULL);
    return true;
}

static UInt64 parseBootArgUInt64OrDefault(const char* prefix, UInt64 defaultVal, UInt64 minVal, UInt64 maxVal) {
    char argBuf[64];
    if (!PE_parse_boot_argn(prefix, argBuf, sizeof(argBuf))) {
        return defaultVal;
    }
    const char* s = argBuf;
    if (s[0] == '=') {
        s++;
    }
    if (*s == '\0') {
        return defaultVal;
    }
    UInt64 acc = 0;
    bool anyDigit = false;
    while (*s != '\0') {
        char c = *s++;
        if (c < '0' || c > '9') {
            return defaultVal;
        }
        anyDigit = true;
        acc = (acc * 10ULL) + static_cast<UInt64>(c - '0');
    }
    if (!anyDigit) {
        return defaultVal;
    }
    if (acc < minVal) return minVal;
    if (acc > maxVal) return maxVal;
    return acc;
}

static UInt64 gShaderQueueDepthOverride = kGfxShaderQueueDepth;
static UInt64 gTileCacheMbOverride    = kGfxTileCacheMB;
static UInt64 gSdmaBurstKbOverride    = kGfxSdmaBurstKB;

static bool parseBootArgHex16(const char* prefix, UInt16& outVal) {
    char argBuf[64];
    if (!PE_parse_boot_argn(prefix, argBuf, sizeof(argBuf))) {
        return false;
    }

    UInt32 parsed = 0;
    if (!parseHexUInt32(argBuf, parsed) || parsed > 0xFFFFU) {
        return false;
    }

    outVal = static_cast<UInt16>(parsed & 0xFFFFU);
    return true;
}

static void syncFlagsFromMask(UInt32 mask, const char* label) {
    gActiveFeatureMask = mask;
    strlcpy(gActiveProfileName, (label != nullptr && label[0] != '\0') ? label : "disabled", sizeof(gActiveProfileName));

    optSmooth60Hz    = (mask & kFeatSmooth60Hz) != 0;
    optMetalSafe     = (mask & kFeatMetalSafe) != 0;
    optGfxAccelHints = (mask & kFeatGfxAccelHints) != 0;
    optPowerHints    = (mask & kFeatPowerHints) != 0;
    optSleepFix      = (mask & kFeatSleepFix) != 0;
    optVerboseLogs   = (mask & kFeatVerboseLogs) != 0;
    optThermalMgmt   = (mask & kFeatThermalMgmt) != 0;
    optFastBoot      = (mask & kFeatFastBoot) != 0;
    optAmoledColor   = (mask & kFeatAmoledColor) != 0;
    optBatterySave   = (mask & kFeatBatterySave) != 0;
    optGfxHacks      = (mask & kFeatGfxHacks) != 0;
}

static void applySingleToken(const char* token, UInt32& mask) {
    if (token == nullptr || token[0] == '\0') {
        return;
    }

    if (asciiEqualCaseInsensitive(token, "off") || asciiEqualCaseInsensitive(token, "reset") || asciiEqualCaseInsensitive(token, "none") || asciiEqualCaseInsensitive(token, "0")) {
        mask = kFeatNone;
    } else if (asciiEqualCaseInsensitive(token, "smooth") || asciiEqualCaseInsensitive(token, "60hz")) {
        mask |= kFeatSmooth60Hz;
    } else if (asciiEqualCaseInsensitive(token, "metal") || asciiEqualCaseInsensitive(token, "metalsafe")) {
        mask |= kFeatMetalSafe;
    } else if (asciiEqualCaseInsensitive(token, "gfx") || asciiEqualCaseInsensitive(token, "accel") || asciiEqualCaseInsensitive(token, "gfxaccel")) {
        mask |= kFeatGfxAccelHints;
    } else if (asciiEqualCaseInsensitive(token, "power") || asciiEqualCaseInsensitive(token, "dpm") || asciiEqualCaseInsensitive(token, "uma")) {
        mask |= kFeatPowerHints;
    } else if (asciiEqualCaseInsensitive(token, "sleep") || asciiEqualCaseInsensitive(token, "wake")) {
        mask |= kFeatSleepFix;
    } else if (asciiEqualCaseInsensitive(token, "verbose") || asciiEqualCaseInsensitive(token, "debug")) {
        mask |= kFeatVerboseLogs;
    } else if (asciiEqualCaseInsensitive(token, "thermal") || asciiEqualCaseInsensitive(token, "cool") || asciiEqualCaseInsensitive(token, "heat")) {
        mask |= kFeatThermalMgmt;
    } else if (asciiEqualCaseInsensitive(token, "boot") || asciiEqualCaseInsensitive(token, "fast") || asciiEqualCaseInsensitive(token, "fastboot")) {
        mask |= kFeatFastBoot;
    } else if (asciiEqualCaseInsensitive(token, "amoled") || asciiEqualCaseInsensitive(token, "oled") || asciiEqualCaseInsensitive(token, "vivid")) {
        mask |= kFeatAmoledColor;
    } else if (asciiEqualCaseInsensitive(token, "battery") || asciiEqualCaseInsensitive(token, "eco") || asciiEqualCaseInsensitive(token, "powersave") || asciiEqualCaseInsensitive(token, "batt")) {
        mask |= kFeatBatterySave;
    } else if (asciiEqualCaseInsensitive(token, "gfxhacks") || asciiEqualCaseInsensitive(token, "hacks") || asciiEqualCaseInsensitive(token, "compositor") || asciiEqualCaseInsensitive(token, "metalopt")) {
        mask |= kFeatGfxHacks;
    } else if (asciiEqualCaseInsensitive(token, "balanced")) {
        mask |= (kFeatSmooth60Hz | kFeatGfxAccelHints | kFeatSleepFix | kFeatThermalMgmt | kFeatFastBoot | kFeatBatterySave);
    } else if (asciiEqualCaseInsensitive(token, "max") || asciiEqualCaseInsensitive(token, "all")) {
        mask |= kFeatAllFeatures;
    } else {
        UInt32 hexVal = 0;
        if (parseHexUInt32(token, hexVal)) {
            mask |= hexVal;
        }
    }
}

static void applyTokenExpressionLocked(const char* expr, bool additive) {
    UInt32 mask = additive ? gActiveFeatureMask : kFeatNone;
    char label[96] = "disabled";

    if (expr != nullptr && expr[0] != '\0') {
        strlcpy(label, expr, sizeof(label));
        char tokenBuf[96];
        strlcpy(tokenBuf, expr, sizeof(tokenBuf));

        char* cursor = tokenBuf;
        while (cursor != nullptr && *cursor != '\0') {
            char* sep = cursor;
            while (*sep != '\0' && *sep != ',' && *sep != '+' && *sep != '|') {
                sep++;
            }
            char saved = *sep;
            *sep = '\0';
            applySingleToken(cursor, mask);
            if (saved == '\0') {
                break;
            }
            cursor = sep + 1;
        }
    }

    if (mask == kFeatNone) {
        syncFlagsFromMask(kFeatNone, "disabled");
    } else {
        if (asciiEqualCaseInsensitive(label, "disabled")) {
            strlcpy(label, "custom", sizeof(label));
        }
        syncFlagsFromMask(mask, label);
    }
}

static IOPCIDevice* findAmdRenoirParentPci(IORegistryEntry* leaf, UInt32& outDeviceId, UInt16& outSubVendor, UInt16& outSubSystem) {
    IORegistryEntry* entry = leaf ? leaf->getParentEntry(gIOServicePlane) : nullptr;
    while (entry != nullptr) {
        IOPCIDevice* pci = OSDynamicCast(IOPCIDevice, entry);
        if (pci != nullptr) {
            UInt32 vendor = WIOKit::readPCIConfigValue(pci, WIOKit::kIOPCIConfigVendorID);
            UInt32 device = WIOKit::readPCIConfigValue(pci, WIOKit::kIOPCIConfigDeviceID);
            if (vendor == kAmdVendorId && (device == kRenoirGreenSardineId1 || device == kRenoirGreenSardineId2)) {
                outDeviceId  = device;
                outSubVendor = static_cast<UInt16>(WIOKit::readPCIConfigValue(pci, WIOKit::kIOPCIConfigSubSystemVendorID));
                outSubSystem = static_cast<UInt16>(WIOKit::readPCIConfigValue(pci, WIOKit::kIOPCIConfigSubSystemID));
                return pci;
            }
        }
        entry = entry->getParentEntry(gIOServicePlane);
    }
    return nullptr;
}

static bool passesBoardFilter(UInt32 deviceId, UInt16 subVendorId, UInt16 subSystemId, bool countSkip) {
    if (optFilterSubVendor && subVendorId != optTargetSubVendor) {
        if (countSkip) {
            gFilteredSkips++;
            if (optVerboseLogs) {
                DBGLOG("NRedOpt", "Skipping AMD iGPU 0x%04x: subvendor 0x%04x != target 0x%04x",
                       deviceId, subVendorId, optTargetSubVendor);
            }
        }
        return false;
    }

    if (optFilterSubSystem && subSystemId != optTargetSubSystem) {
        if (countSkip) {
            gFilteredSkips++;
            if (optVerboseLogs) {
                DBGLOG("NRedOpt", "Skipping AMD iGPU 0x%04x: subsystem 0x%04x != target 0x%04x",
                       deviceId, subSystemId, optTargetSubSystem);
            }
        }
        return false;
    }

    return true;
}

static void releaseCachedRegistryRefsLocked() {
    if (gCachedPci != nullptr) {
        gCachedPci->release();
        gCachedPci = nullptr;
    }
    if (gCachedFb != nullptr) {
        gCachedFb->release();
        gCachedFb = nullptr;
    }
    if (gCachedAccel != nullptr) {
        gCachedAccel->release();
        gCachedAccel = nullptr;
    }
}

static void clearPciProperties(IOPCIDevice* pci, bool clearAll) {
    if (pci == nullptr) {
        return;
    }

    if (!optPowerHints || clearAll) {
        pci->removeProperty("NRedOpt,PCIePowerManaged");
        pci->removeProperty("NRedOpt,PowerBudgetHintMB");
        pci->removeProperty("NRedOpt,AmdDpmHint");
        pci->removeProperty("NRedOpt,AmdUmaLocked512MB");
        pci->removeProperty("NRedOpt,AmdGFX9ClockCapHint");
        pci->removeProperty("NRedOpt,AmdCStateSafeHint");
    }

    if (!optGfxAccelHints || clearAll) {
        pci->removeProperty("NRedOpt,AmdGfxAccelEnabled");
        pci->removeProperty("NRedOpt,AmdSdmaQueueSmoothHint");
        pci->removeProperty("NRedOpt,AmdGttDynamicPoolHint");
        pci->removeProperty("NRedOpt,AmdPciePrefetchBarHint");
        pci->removeProperty("NRedOpt,AmdVramApertureCoalesce");
    }

    if (!optThermalMgmt || clearAll) {
        pci->removeProperty("NRedOpt,AmdThermalManaged");
        pci->removeProperty("NRedOpt,AmdTctlTargetC");
        pci->removeProperty("NRedOpt,AmdTctlThrottleC");
        pci->removeProperty("NRedOpt,AmdStapmSustainedW");
        pci->removeProperty("NRedOpt,AmdGfxIdleClockGateHint");
        pci->removeProperty("NRedOpt,AmdSmuThermalCurveHint");
    }

    if (!optFastBoot || clearAll) {
        pci->removeProperty("NRedOpt,FastBootInit");
        pci->removeProperty("NRedOpt,AmdEarlyPspHandshakeHint");
        pci->removeProperty("NRedOpt,AmdDeferredProbeSkip");
    }

    if (clearAll) {
        pci->removeProperty("NRedOpt,SubSystemVendorID");
        pci->removeProperty("NRedOpt,SubSystemDeviceID");
        pci->removeProperty("NRedOpt,DetectedApertureMB");
        pci->removeProperty("NRedOpt,VRAMBudgetMB");
        pci->removeProperty("NRedOpt,AmdAsicFamily");
    }
}

static void clearFramebufferProperties(IOFramebuffer* fb, bool clearAll) {
    if (fb == nullptr) {
        return;
    }

    if (!optSmooth60Hz || clearAll) {
        fb->removeProperty("NRedOpt,60HzSmooth");
        fb->removeProperty("NRedOpt,InternalPanel60Hz");
        fb->removeProperty("NRedOpt,BacklightCurveSmooth");
        fb->removeProperty("NRedOpt,AmdCursorOverlaySafe");
    }

    if (!optMetalSafe || clearAll) {
        fb->removeProperty("NRedOpt,AmdVcnDecSafeHint");
        fb->removeProperty("NRedOpt,AmdMetalBatchGuard");
    }

    if (!optGfxAccelHints || clearAll) {
        fb->removeProperty("NRedOpt,AmdCompositorVSyncHint");
        fb->removeProperty("NRedOpt,AmdDisplaySurfaceCacheHint");
        fb->removeProperty("NRedOpt,AmdTripleBufferSurfaceHint");
        fb->removeProperty("NRedOpt,AmdLinearTileBlitFastPath");
        fb->removeProperty("NRedOpt,AmdWindowServerLayerCap");
    }

    if (!optThermalMgmt || clearAll) {
        fb->removeProperty("NRedOpt,AmdThermalDisplayBudget");
        fb->removeProperty("NRedOpt,AmdPsrIdlePowerSaveHint");
    }

    if (!optFastBoot || clearAll) {
        fb->removeProperty("NRedOpt,FastDisplayProbeHint");
        fb->removeProperty("NRedOpt,SkipRedundantEdidPoll");
    }

    if (!optAmoledColor || clearAll) {
        fb->removeProperty("NRedOpt,IpsAmoledToneEnabled");
        fb->removeProperty("NRedOpt,AmoledVividColorBoost");
        fb->removeProperty("NRedOpt,AmoledDeepBlackContrast");
        fb->removeProperty("NRedOpt,AmoledGammaCurveTenths");
        fb->removeProperty("NRedOpt,AmoledSaturationPct");
        fb->removeProperty("NRedOpt,AmoledContrastPct");
        fb->removeProperty("NRedOpt,AmoledColorSpaceHint");
        fb->removeProperty("NRedOpt,IpsPanelTypeHint");
    }

    if (clearAll) {
        fb->removeProperty("NRedOpt,SubSystemVendorID");
        fb->removeProperty("NRedOpt,SubSystemDeviceID");
        fb->removeProperty("NRedOpt,ConnectionCount");
        fb->removeProperty("NRedOpt,VRAMBudgetMB");
        fb->removeProperty("NRedOpt,DetectedApertureMB");
        fb->removeProperty("NRedOpt,AmdAsicFamily");
    }
}

static void clearAcceleratorProperties(IOService* accel, bool clearAll) {
    if (accel == nullptr) {
        return;
    }

    if (!optSmooth60Hz || clearAll) {
        accel->removeProperty("NRedOpt,VSyncFramePacing60Hz");
    }

    if (!optMetalSafe || clearAll) {
        accel->removeProperty("NRedOpt,AmdMetalBatchGuard");
    }

    if (!optThermalMgmt || clearAll) {
        accel->removeProperty("NRedOpt,AmdThermalPaceClamp");
        accel->removeProperty("NRedOpt,AmdThermalTargetC");
    }

    if (!optFastBoot || clearAll) {
        accel->removeProperty("NRedOpt,FastShaderWarmupHint");
    }

    if (!optAmoledColor || clearAll) {
        accel->removeProperty("NRedOpt,IpsAmoledLutHint");
        accel->removeProperty("NRedOpt,AmoledSaturationPct");
        accel->removeProperty("NRedOpt,AmoledContrastPct");
    }

    if (!optGfxAccelHints || clearAll) {
        accel->removeProperty("NRedOpt,GfxAccelTuned");
        accel->removeProperty("NRedOpt,IOAccelSmoothScheduling");
        accel->removeProperty("NRedOpt,QuartzExtremePreferred");
        accel->removeProperty("NRedOpt,MetalLowMemPacing");
        accel->removeProperty("NRedOpt,MetalCommandQueueDepth");
        accel->removeProperty("NRedOpt,ShaderCacheCoalesceHint");
        accel->removeProperty("NRedOpt,SurfacePurgeThresholdMB");
        accel->removeProperty("NRedOpt,IOSurfaceTextureRecycle");
        accel->removeProperty("NRedOpt,MetalAsyncComputeQueues");
        accel->removeProperty("NRedOpt,CoreAnimationLayerBatchHint");
        accel->removeProperty("NRedOpt,AmdGfx9WavefrontPacking");
        accel->removeProperty("NRedOpt,AmdZeroCopyDisplayBlit");
        accel->removeProperty("NRedOpt,AmdRingBufferPreallocKB");
        accel->removeProperty("NRedOpt,VRAMBudgetMB");
        accel->removeProperty("NRedOpt,DetectedApertureMB");
        accel->removeProperty("NRedOpt,AmdAsicFamily");
        accel->removeProperty("NRedOpt,VSyncFramePacing60Hz");
        accel->removeProperty("NRedOpt,AmdMetalBatchGuard");
        accel->removeProperty("NRedOpt,AmdThermalPaceClamp");
        accel->removeProperty("NRedOpt,AmdThermalTargetC");
        accel->removeProperty("NRedOpt,FastShaderWarmupHint");
        accel->removeProperty("NRedOpt,IpsAmoledLutHint");
        accel->removeProperty("NRedOpt,AmoledSaturationPct");
        accel->removeProperty("NRedOpt,AmoledContrastPct");
    }
}

static void clearDisabledFeaturePropertiesLocked() {
    bool clearAll = (gActiveFeatureMask == kFeatNone);

    if (gCachedPci != nullptr || gCachedFb != nullptr) {
        clearPciProperties(gCachedPci, clearAll);
        clearFramebufferProperties(gCachedFb, clearAll);
    } else {
        OSDictionary* fbMatch = IOService::serviceMatching("IOFramebuffer");
        if (fbMatch != nullptr) {
            OSIterator* iter = IOService::getMatchingServices(fbMatch);
            fbMatch->release();
            if (iter != nullptr) {
                IOService* service = nullptr;
                while ((service = OSDynamicCast(IOService, iter->getNextObject())) != nullptr) {
                    IOFramebuffer* fb = OSDynamicCast(IOFramebuffer, service);
                    if (fb == nullptr) {
                        continue;
                    }
                    UInt32 devId = 0;
                    UInt16 subVen = 0;
                    UInt16 subSys = 0;
                    IOPCIDevice* pci = findAmdRenoirParentPci(fb, devId, subVen, subSys);
                    if (pci == nullptr) {
                        continue;
                    }
                    clearPciProperties(pci, clearAll);
                    clearFramebufferProperties(fb, clearAll);
                }
                iter->release();
            }
        }
    }

    if (gCachedAccel != nullptr) {
        clearAcceleratorProperties(gCachedAccel, clearAll);
    } else {
        OSDictionary* accelMatch = IOService::serviceMatching("IOAccelerator");
        if (accelMatch != nullptr) {
            OSIterator* iter = IOService::getMatchingServices(accelMatch);
            accelMatch->release();
            if (iter != nullptr) {
                IOService* service = nullptr;
                while ((service = OSDynamicCast(IOService, iter->getNextObject())) != nullptr) {
                    UInt32 devId = 0;
                    UInt16 subVen = 0;
                    UInt16 subSys = 0;
                    IOPCIDevice* pci = findAmdRenoirParentPci(service, devId, subVen, subSys);
                    if (pci == nullptr) {
                        continue;
                    }
                    clearAcceleratorProperties(service, clearAll);
                }
                iter->release();
            }
        }
    }

    if (!optGfxAccelHints || clearAll) {
        gAccelNodeCount = 0;
        optAppliedAccel = false;
    }

    if (clearAll) {
        optAppliedTuning = false;
    }
}

static void resolveDynamicBootArgs() {
    applyTokenExpressionLocked(nullptr, false);

    char modeArg[96];
    if (PE_parse_boot_argn("nredopt", modeArg, sizeof(modeArg))) {
        const char* val = modeArg;
        if (val[0] == '=') {
            val++;
        }
        if (val[0] != '\0') {
            applyTokenExpressionLocked(val, false);
        }
    }

    UInt32 extraMask = kFeatNone;
    if (checkKernelArgument("-NRedOptSmooth")) {
        extraMask |= kFeatSmooth60Hz;
    }
    if (checkKernelArgument("-NRedOptMetalSafe")) {
        extraMask |= kFeatMetalSafe;
    }
    if (checkKernelArgument("-NRedOptGfxAccel")) {
        extraMask |= kFeatGfxAccelHints;
    }
    if (checkKernelArgument("-NRedOptPowerHints")) {
        extraMask |= kFeatPowerHints;
    }
    if (checkKernelArgument("-NRedOptSleepFix")) {
        extraMask |= kFeatSleepFix;
    }
    if (checkKernelArgument("-NRedOptThermal")) {
        extraMask |= kFeatThermalMgmt;
    }
    if (checkKernelArgument("-NRedOptFastBoot")) {
        extraMask |= kFeatFastBoot;
    }
    if (checkKernelArgument("-NRedOptAmoled")) {
        extraMask |= kFeatAmoledColor;
    }
    if (checkKernelArgument("-NRedOptBattery") || checkKernelArgument("-NRedOptEco")) {
        extraMask |= kFeatBatterySave;
    }
    if (checkKernelArgument("-NRedOptGfxHacks") || checkKernelArgument("-NRedOptCompositor")) {
        extraMask |= kFeatGfxHacks;
    }
    if (checkKernelArgument("-NRedOptVerbose") || checkKernelArgument("nredopt_verbose=1")) {
        extraMask |= kFeatVerboseLogs;
    }

    if (extraMask != kFeatNone) {
        syncFlagsFromMask(gActiveFeatureMask | extraMask, gActiveProfileName);
    }

    if (checkKernelArgument("-NRedOptOff")) {
        syncFlagsFromMask(kFeatNone, "off");
    }

    gShaderQueueDepthOverride = parseBootArgUInt64OrDefault("-NRedOptShaderQueue", kGfxShaderQueueDepth, 1ULL, 16ULL);
    gTileCacheMbOverride    = parseBootArgUInt64OrDefault("-NRedOptTileCacheMB", kGfxTileCacheMB, 32ULL, 1024ULL);
    gSdmaBurstKbOverride    = parseBootArgUInt64OrDefault("-NRedOptSdmaBurstKB", kGfxSdmaBurstKB, 256ULL, 32768ULL);

    optFilterSubVendor = parseBootArgHex16("-NRedOptSubVendor", optTargetSubVendor);
    optFilterSubSystem = parseBootArgHex16("-NRedOptSubSystem", optTargetSubSystem);
}

static void applyLiveSysctlInputLocked(const char* rawInput) {
    if (rawInput == nullptr) {
        return;
    }

    char clean[96];
    size_t len = 0;
    for (size_t i = 0; rawInput[i] != '\0' && len + 1 < sizeof(clean); i++) {
        char c = rawInput[i];
        if (c == '\r' || c == '\n') {
            break;
        }
        if (c == ' ' || c == '\t') {
            continue;
        }
        clean[len++] = c;
    }
    clean[len] = '\0';

    if (clean[0] == '\0') {
        return;
    }

    bool additive = false;
    const char* expr = clean;
    if (expr[0] == '+') {
        additive = true;
        expr++;
    } else if (expr[0] == '-') {
        UInt32 removeMask = 0;
        applySingleToken(expr + 1, removeMask);
        if (removeMask != 0) {
            UInt32 nextMask = (gActiveFeatureMask & ~removeMask);
            syncFlagsFromMask(nextMask, nextMask == kFeatNone ? "disabled" : "live");
        }
        gApplyCount++;
        syncServiceStatusNode();
        if (gActiveFeatureMask != kFeatNone) {
            scheduleAsyncRegistrySync(true);
        }
        return;
    }

    applyTokenExpressionLocked(expr, additive);
    gApplyCount++;
    if (optGfxHacks) {
        gGfxHackProfileHits++;
    }
    syncServiceStatusNode();
    if (gActiveFeatureMask != kFeatNone) {
        scheduleAsyncRegistrySync(true);
    }
}
static int nredOptSysctlHandler(struct sysctl_oid* oidp, void* arg1, int arg2, struct sysctl_req* req) {
    char snapshot[sizeof(gSysctlStatusBuf)];

    if (gOptLock != nullptr) {
        IORecursiveLockLock(gOptLock);
    }
    strlcpy(snapshot, gSysctlStatusBuf, sizeof(snapshot));
    if (gOptLock != nullptr) {
        IORecursiveLockUnlock(gOptLock);
    }

    int err = sysctl_handle_string(oidp, snapshot, sizeof(snapshot), req);
    if (err != 0) {
        return err;
    }

    if (req != nullptr && req->newptr != USER_ADDR_NULL && req->newlen > 0) {
        char inputBuf[96];
        size_t copyLen = req->newlen < sizeof(inputBuf) - 1 ? req->newlen : sizeof(inputBuf) - 1;
        err = copyin(req->newptr, inputBuf, copyLen);
        if (err == 0) {
            inputBuf[copyLen] = '\0';
            if (gOptLock != nullptr) {
                IORecursiveLockLock(gOptLock);
            }
            applyLiveSysctlInputLocked(inputBuf);
            if (gOptLock != nullptr) {
                IORecursiveLockUnlock(gOptLock);
            }
        }
    }

    return err;
}

SYSCTL_PROC(
    _debug,
    OID_AUTO,
    nredopt,
    CTLTYPE_STRING | CTLFLAG_RW | CTLFLAG_LOCKED,
    nullptr,
    0,
    nredOptSysctlHandler,
    "A",
    "NootedRedOpt AMD Ryzen 7 7730U live writable profile/token control and status"
);

static void registerNredOptSysctl() {
    if (!gSysctlRegistered) {
        sysctl_register_oid(&sysctl__debug_nredopt);
        gSysctlRegistered = true;
    }
}

static void unregisterNredOptSysctl() {
    if (gSysctlRegistered) {
        sysctl_unregister_oid(&sysctl__debug_nredopt);
        gSysctlRegistered = false;
    }
}

static void formatFilterSummary(char* buf, size_t bufLen) {
    if (optFilterSubVendor && optFilterSubSystem) {
        snprintf(buf, bufLen, "0x%04x:0x%04x",
                 static_cast<unsigned int>(optTargetSubVendor),
                 static_cast<unsigned int>(optTargetSubSystem));
    } else if (optFilterSubVendor) {
        snprintf(buf, bufLen, "0x%04x:*", static_cast<unsigned int>(optTargetSubVendor));
    } else if (optFilterSubSystem) {
        snprintf(buf, bufLen, "*:0x%04x", static_cast<unsigned int>(optTargetSubSystem));
    } else {
        strlcpy(buf, "none", bufLen);
    }
}

static void refreshSysctlSnapshot() {
    char filterStr[32];
    formatFilterSummary(filterStr, sizeof(filterStr));

    bool isEnabled = (gActiveFeatureMask != kFeatNone);
    snprintf(
        gSysctlStatusBuf,
        sizeof(gSysctlStatusBuf),
        "version=%s profile=%s mask=0x%03x enabled=%d active=%d arch=%s device=0x%04x subsys=0x%04x:0x%04x filter_sub=%s vram_mb=512 aperture_mb=%llu conns=%llu accel_nodes=%llu thermal=%d fastboot=%d amoled=%d battery=%d batt_mw=%llu gfx_hacks=%d tile_mb=%llu sdma_kb=%llu apply_us=%llu hooks=%llu skipped=%llu applies=%llu wakes=%llu pwr_events=%llu hack_hits=%llu",
        xStringify(MODULE_VERSION),
        gActiveProfileName,
        static_cast<unsigned int>(gActiveFeatureMask),
        isEnabled ? 1 : 0,
        optAppliedTuning ? 1 : 0,
        amdAsicNameForDevice(gMatchedDeviceId),
        static_cast<unsigned int>(gMatchedDeviceId),
        static_cast<unsigned int>(gMatchedSubVendor),
        static_cast<unsigned int>(gMatchedSubSystem),
        filterStr,
        kRyzenUmaBudgetMB,
        gDetectedAperture,
        static_cast<unsigned long long>(gConnCount),
        gAccelNodeCount,
        optThermalMgmt ? 1 : 0,
        optFastBoot ? 1 : 0,
        optAmoledColor ? 1 : 0,
        optBatterySave ? 1 : 0,
        optBatterySave ? kBatteryIdlePowerMW : 0ULL,
        optGfxHacks ? 1 : 0,
        optGfxHacks ? gTileCacheMbOverride : 0ULL,
        optGfxHacks ? gSdmaBurstKbOverride : 0ULL,
        gBootApplyUs,
        gKextHookHits,
        gFilteredSkips,
        gApplyCount,
        gWakeCount,
        gPowerStateChanges,
        gGfxHackProfileHits
    );
}

static UInt64 detectIgpuApertureMB(IOPCIDevice* pci) {
    if (pci == nullptr) {
        return 0;
    }

    UInt64 maxApertureBytes = 0;
    IOItemCount memCount = pci->getDeviceMemoryCount();
    for (IOItemCount i = 0; i < memCount; i++) {
        IODeviceMemory* mem = pci->getDeviceMemoryWithIndex(i);
        if (mem != nullptr) {
            IOByteCount len = mem->getLength();
            if (len > maxApertureBytes) {
                maxApertureBytes = len;
            }
        }
    }
    return maxApertureBytes / (1024ULL * 1024ULL);
}

static IOItemCount countActiveFramebufferConnections(IOFramebuffer* fb) {
    if (fb == nullptr) {
        return 0;
    }

    IOItemCount count = fb->getConnectionCount();
    if (count == 0) {
        count = 1;
    }
    return count;
}

static void populateAcceleratorNodeProperties(IOService* service, UInt32 devId, UInt64 apertureMB) {
    if (service == nullptr) {
        return;
    }

    OSString* asicStr = OSString::withCString(amdAsicNameForDevice(devId));
    if (asicStr != nullptr) {
        service->setProperty("NRedOpt,AmdAsicFamily", asicStr);
        asicStr->release();
    }

    service->setProperty("NRedOpt,GfxAccelTuned", kOSBooleanTrue);
    service->setProperty("NRedOpt,IOAccelSmoothScheduling", kOSBooleanTrue);
    service->setProperty("NRedOpt,QuartzExtremePreferred", kOSBooleanTrue);
    service->setProperty("NRedOpt,MetalLowMemPacing", kOSBooleanTrue);
    service->setProperty("NRedOpt,MetalCommandQueueDepth", 2ULL, 32);
    service->setProperty("NRedOpt,ShaderCacheCoalesceHint", kOSBooleanTrue);
    service->setProperty("NRedOpt,SurfacePurgeThresholdMB", 384ULL, 64);
    service->setProperty("NRedOpt,IOSurfaceTextureRecycle", kOSBooleanTrue);
    service->setProperty("NRedOpt,MetalAsyncComputeQueues", 2ULL, 32);
    service->setProperty("NRedOpt,CoreAnimationLayerBatchHint", kOSBooleanTrue);
    service->setProperty("NRedOpt,AmdGfx9WavefrontPacking", kOSBooleanTrue);
    service->setProperty("NRedOpt,AmdZeroCopyDisplayBlit", kOSBooleanTrue);
    service->setProperty("NRedOpt,AmdRingBufferPreallocKB", 2048ULL, 64);
    service->setProperty("NRedOpt,VRAMBudgetMB", kRyzenUmaBudgetMB, 64);
    service->setProperty("NRedOpt,DetectedApertureMB", apertureMB, 64);

    if (optMetalSafe) {
        service->setProperty("NRedOpt,AmdMetalBatchGuard", kOSBooleanTrue);
    } else {
        service->removeProperty("NRedOpt,AmdMetalBatchGuard");
    }
    if (optSmooth60Hz) {
        service->setProperty("NRedOpt,VSyncFramePacing60Hz", kOSBooleanTrue);
    } else {
        service->removeProperty("NRedOpt,VSyncFramePacing60Hz");
    }
    if (optThermalMgmt) {
        service->setProperty("NRedOpt,AmdThermalPaceClamp", kOSBooleanTrue);
        service->setProperty("NRedOpt,AmdThermalTargetC", kThermalTargetTctlC, 32);
    } else {
        service->removeProperty("NRedOpt,AmdThermalPaceClamp");
        service->removeProperty("NRedOpt,AmdThermalTargetC");
    }
    if (optFastBoot) {
        service->setProperty("NRedOpt,FastShaderWarmupHint", kOSBooleanTrue);
    } else {
        service->removeProperty("NRedOpt,FastShaderWarmupHint");
    }
    if (optAmoledColor) {
        service->setProperty("NRedOpt,IpsAmoledLutHint", kOSBooleanTrue);
        service->setProperty("NRedOpt,AmoledSaturationPct", kAmoledSaturationPct, 32);
        service->setProperty("NRedOpt,AmoledContrastPct", kAmoledContrastPct, 32);
    } else {
        service->removeProperty("NRedOpt,IpsAmoledLutHint");
        service->removeProperty("NRedOpt,AmoledSaturationPct");
        service->removeProperty("NRedOpt,AmoledContrastPct");
    }
}

static UInt64 applyAmdAcceleratorHints(UInt64 apertureMB, bool forceReapply = false) {
    if (gActiveFeatureMask == kFeatNone || !optGfxAccelHints) {
        return 0;
    }

    if (gCachedAccel != nullptr) {
        if (!optAppliedAccel || forceReapply) {
            populateAcceleratorNodeProperties(gCachedAccel, gMatchedDeviceId, apertureMB);
            optAppliedAccel = true;
        }
        return 1;
    }

    OSDictionary* accelMatch = IOService::serviceMatching("IOAccelerator");
    if (accelMatch == nullptr) {
        return 0;
    }

    OSIterator* iter = IOService::getMatchingServices(accelMatch);
    accelMatch->release();
    if (iter == nullptr) {
        return 0;
    }

    UInt64 tunedAccelerators = 0;
    IOService* service = nullptr;
    while ((service = OSDynamicCast(IOService, iter->getNextObject())) != nullptr) {
        UInt32 devId = 0;
        UInt16 subVen = 0;
        UInt16 subSys = 0;
        IOPCIDevice* pci = findAmdRenoirParentPci(service, devId, subVen, subSys);
        if (pci == nullptr) {
            continue;
        }
        if (!passesBoardFilter(devId, subVen, subSys, false)) {
            continue;
        }

        if (gCachedAccel == nullptr) {
            service->retain();
            gCachedAccel = service;
        }

        tunedAccelerators++;
        populateAcceleratorNodeProperties(service, devId, apertureMB);
        optAppliedAccel = true;

        if (optVerboseLogs) {
            DBGLOG("NRedOpt", "Applied IOAccelerator smoothness hints on %s (dev=0x%04x aperture=%lluMB amoled=%d)",
                   service->getName(), devId, apertureMB, optAmoledColor ? 1 : 0);
        }

        if (optFastBoot) {
            break;
        }
    }

    iter->release();
    return tunedAccelerators;
}

static void populatePciAndFramebufferProperties(IOPCIDevice* matchedPci, IOFramebuffer* fb, UInt32 matchedDeviceId, UInt16 subVendorId, UInt16 subSystemId, UInt64 apertureMB, IOItemCount connCount) {
    clearPciProperties(matchedPci, false);
    clearFramebufferProperties(fb, false);

    OSString* asicStr = OSString::withCString(amdAsicNameForDevice(matchedDeviceId));
    if (optPowerHints) {
        matchedPci->setProperty("NRedOpt,PCIePowerManaged", kOSBooleanTrue);
        matchedPci->setProperty("NRedOpt,PowerBudgetHintMB", kRyzenUmaBudgetMB, 64);
        matchedPci->setProperty("NRedOpt,AmdDpmHint", kOSBooleanTrue);
        matchedPci->setProperty("NRedOpt,AmdUmaLocked512MB", kOSBooleanTrue);
        matchedPci->setProperty("NRedOpt,AmdGFX9ClockCapHint", kOSBooleanTrue);
        matchedPci->setProperty("NRedOpt,AmdCStateSafeHint", kOSBooleanTrue);
    }
    if (optGfxAccelHints) {
        matchedPci->setProperty("NRedOpt,AmdGfxAccelEnabled", kOSBooleanTrue);
        matchedPci->setProperty("NRedOpt,AmdSdmaQueueSmoothHint", kOSBooleanTrue);
        matchedPci->setProperty("NRedOpt,AmdGttDynamicPoolHint", kOSBooleanTrue);
        matchedPci->setProperty("NRedOpt,AmdPciePrefetchBarHint", kOSBooleanTrue);
        matchedPci->setProperty("NRedOpt,AmdVramApertureCoalesce", kOSBooleanTrue);
    }
    if (optThermalMgmt) {
        matchedPci->setProperty("NRedOpt,AmdThermalManaged", kOSBooleanTrue);
        matchedPci->setProperty("NRedOpt,AmdTctlTargetC", kThermalTargetTctlC, 32);
        matchedPci->setProperty("NRedOpt,AmdTctlThrottleC", kThermalThrottleC, 32);
        matchedPci->setProperty("NRedOpt,AmdStapmSustainedW", kThermalSustainedW, 32);
        matchedPci->setProperty("NRedOpt,AmdGfxIdleClockGateHint", kOSBooleanTrue);
        matchedPci->setProperty("NRedOpt,AmdSmuThermalCurveHint", kOSBooleanTrue);
    }
    if (optFastBoot) {
        matchedPci->setProperty("NRedOpt,FastBootInit", kOSBooleanTrue);
        matchedPci->setProperty("NRedOpt,AmdEarlyPspHandshakeHint", kOSBooleanTrue);
        matchedPci->setProperty("NRedOpt,AmdDeferredProbeSkip", kOSBooleanTrue);
    }
    matchedPci->setProperty("NRedOpt,SubSystemVendorID", static_cast<UInt64>(subVendorId), 32);
    matchedPci->setProperty("NRedOpt,SubSystemDeviceID", static_cast<UInt64>(subSystemId), 32);
    matchedPci->setProperty("NRedOpt,DetectedApertureMB", apertureMB, 64);
    matchedPci->setProperty("NRedOpt,VRAMBudgetMB", kRyzenUmaBudgetMB, 64);
    if (asicStr != nullptr) {
        matchedPci->setProperty("NRedOpt,AmdAsicFamily", asicStr);
    }

    if (optSmooth60Hz) {
        fb->setProperty("NRedOpt,60HzSmooth", kOSBooleanTrue);
        fb->setProperty("NRedOpt,InternalPanel60Hz", kOSBooleanTrue);
        fb->setProperty("NRedOpt,BacklightCurveSmooth", kOSBooleanTrue);
        fb->setProperty("NRedOpt,AmdCursorOverlaySafe", kOSBooleanTrue);
    }
    if (optMetalSafe) {
        fb->setProperty("NRedOpt,AmdVcnDecSafeHint", kOSBooleanTrue);
        fb->setProperty("NRedOpt,AmdMetalBatchGuard", kOSBooleanTrue);
    }
    if (optGfxAccelHints) {
        fb->setProperty("NRedOpt,AmdCompositorVSyncHint", kOSBooleanTrue);
        fb->setProperty("NRedOpt,AmdDisplaySurfaceCacheHint", kOSBooleanTrue);
        fb->setProperty("NRedOpt,AmdTripleBufferSurfaceHint", kOSBooleanTrue);
        fb->setProperty("NRedOpt,AmdLinearTileBlitFastPath", kOSBooleanTrue);
        fb->setProperty("NRedOpt,AmdWindowServerLayerCap", 64ULL, 32);
    }
    if (optThermalMgmt) {
        fb->setProperty("NRedOpt,AmdThermalDisplayBudget", kOSBooleanTrue);
        fb->setProperty("NRedOpt,AmdPsrIdlePowerSaveHint", kOSBooleanTrue);
    }
    if (optFastBoot) {
        fb->setProperty("NRedOpt,FastDisplayProbeHint", kOSBooleanTrue);
        fb->setProperty("NRedOpt,SkipRedundantEdidPoll", kOSBooleanTrue);
    }
    if (optAmoledColor) {
        fb->setProperty("NRedOpt,IpsAmoledToneEnabled", kOSBooleanTrue);
        fb->setProperty("NRedOpt,AmoledVividColorBoost", kOSBooleanTrue);
        fb->setProperty("NRedOpt,AmoledDeepBlackContrast", kOSBooleanTrue);
        fb->setProperty("NRedOpt,AmoledGammaCurveTenths", kAmoledGammaTenths, 32);
        fb->setProperty("NRedOpt,AmoledSaturationPct", kAmoledSaturationPct, 32);
        fb->setProperty("NRedOpt,AmoledContrastPct", kAmoledContrastPct, 32);

        OSString* panelTypeStr = OSString::withCString("IPS-to-AMOLED-Tone");
        if (panelTypeStr != nullptr) {
            fb->setProperty("NRedOpt,IpsPanelTypeHint", panelTypeStr);
            panelTypeStr->release();
        }
        OSString* colorSpaceStr = OSString::withCString("DisplayP3-Vivid-OLED");
        if (colorSpaceStr != nullptr) {
            fb->setProperty("NRedOpt,AmoledColorSpaceHint", colorSpaceStr);
            colorSpaceStr->release();
        }
    }
    fb->setProperty("NRedOpt,SubSystemVendorID", static_cast<UInt64>(subVendorId), 32);
    fb->setProperty("NRedOpt,SubSystemDeviceID", static_cast<UInt64>(subSystemId), 32);
    fb->setProperty("NRedOpt,ConnectionCount", static_cast<UInt64>(connCount), 64);
    fb->setProperty("NRedOpt,VRAMBudgetMB", kRyzenUmaBudgetMB, 64);
    fb->setProperty("NRedOpt,DetectedApertureMB", apertureMB, 64);
    if (asicStr != nullptr) {
        fb->setProperty("NRedOpt,AmdAsicFamily", asicStr);
        asicStr->release();
    }

    if (optSmooth60Hz && optVerboseLogs) {
        for (IOIndex idx = 0; idx < static_cast<IOIndex>(connCount); idx++) {
            uintptr_t currentAttr = 0;
            if (fb->getAttributeForConnection(idx, kOptRefreshAttr, &currentAttr) == kIOReturnSuccess) {
                DBGLOG("NRedOpt", "AMD %s (0x%04x subsys 0x%04x:0x%04x) FB %p conn %u attr 'refr'=0x%lx aperture=%lluMB",
                       amdAsicNameForDevice(matchedDeviceId), matchedDeviceId, subVendorId, subSystemId, fb,
                       static_cast<unsigned int>(idx), currentAttr, apertureMB);
            }
        }
    }
}

static void syncServiceStatusNode() {
    refreshSysctlSnapshot();
    if (gService != nullptr) {
        gService->updateStatusNode(
            optAppliedTuning,
            gMatchedDeviceId,
            gMatchedSubVendor,
            gMatchedSubSystem,
            gDetectedAperture,
            gConnCount,
            gAccelNodeCount,
            gApplyCount,
            gWakeCount
        );
    }
}

static void applyRegistryHintsWorker(void* arg, wait_result_t) {
    bool forceReapply = (arg != nullptr);
    bool allowRegistryProps = checkKernelArgument("-NRedOptApplyRegistryProps");

    if (gOptLock != nullptr) {
        IORecursiveLockLock(gOptLock);
    }

    if (gActiveFeatureMask == kFeatNone) {
        if (allowRegistryProps) {
            clearDisabledFeaturePropertiesLocked();
        }
        gAccelNodeCount = 0;
        optAppliedAccel = false;
        optAppliedTuning = false;
        syncServiceStatusNode();
        if (gOptLock != nullptr) {
            IORecursiveLockUnlock(gOptLock);
        }
        return;
    }

    UInt64 startUs = getCurrentTimeMicros();
    UInt32 snapMask = gActiveFeatureMask;
    bool snapSmooth = optSmooth60Hz;
    bool snapMetal = optMetalSafe;
    bool snapGfxAccel = optGfxAccelHints;
    bool snapPower = optPowerHints;
    bool snapThermal = optThermalMgmt;
    bool snapFastBoot = optFastBoot;
    bool snapAmoled = optAmoledColor;
    bool snapBattery = optBatterySave;
    bool snapGfxHacks = optGfxHacks;
    bool snapVerbose = optVerboseLogs;
    bool snapFilterVen = optFilterSubVendor;
    UInt16 snapTargetVen = optTargetSubVendor;
    bool snapFilterSys = optFilterSubSystem;
    UInt16 snapTargetSys = optTargetSubSystem;

    // Release gOptLock before performing IOKit matching or registry property updates
    // on this detached kernel thread so sysctl/UI locks never contend with WindowServer.
    if (gOptLock != nullptr) {
        IORecursiveLockUnlock(gOptLock);
    }

    IOPCIDevice* matchedPci = nullptr;
    IOFramebuffer* matchedFb = nullptr;
    UInt32 devId = 0;
    UInt16 subVen = 0;
    UInt16 subSys = 0;
    UInt64 apertureMB = 0;
    IOItemCount connCount = 0;
    UInt64 tunedAccels = 0;

    OSDictionary* fbMatch = IOService::serviceMatching("IOFramebuffer");
    if (fbMatch != nullptr) {
        OSIterator* iter = IOService::getMatchingServices(fbMatch);
        fbMatch->release();
        if (iter != nullptr) {
            IOService* service = nullptr;
            while ((service = OSDynamicCast(IOService, iter->getNextObject())) != nullptr) {
                IOFramebuffer* fb = OSDynamicCast(IOFramebuffer, service);
                if (fb == nullptr) {
                    continue;
                }

                UInt32 curDev = 0;
                UInt16 curVen = 0;
                UInt16 curSys = 0;
                IOPCIDevice* pci = findAmdRenoirParentPci(fb, curDev, curVen, curSys);
                if (pci == nullptr) {
                    continue;
                }

                if (snapFilterVen && curVen != snapTargetVen) {
                    if (snapVerbose) {
                        DBGLOG("NRedOpt", "Async skip AMD iGPU 0x%04x: subvendor 0x%04x != target 0x%04x",
                               curDev, curVen, snapTargetVen);
                    }
                    continue;
                }
                if (snapFilterSys && curSys != snapTargetSys) {
                    if (snapVerbose) {
                        DBGLOG("NRedOpt", "Async skip AMD iGPU 0x%04x: subsystem 0x%04x != target 0x%04x",
                               curDev, curSys, snapTargetSys);
                    }
                    continue;
                }

                matchedPci = pci;
                matchedFb = fb;
                devId = curDev;
                subVen = curVen;
                subSys = curSys;
                apertureMB = detectIgpuApertureMB(pci);
                connCount = countActiveFramebufferConnections(fb);

                if (allowRegistryProps) {
                    populatePciAndFramebufferProperties(pci, fb, devId, subVen, subSys, apertureMB, connCount);
                }

                if (snapFastBoot) {
                    break;
                }
            }
            iter->release();
        }
    }

    if (matchedPci == nullptr) {
        OSDictionary* pciMatch = IOService::serviceMatching("IOPCIDevice");
        if (pciMatch != nullptr) {
            OSIterator* iter = IOService::getMatchingServices(pciMatch);
            pciMatch->release();
            if (iter != nullptr) {
                IOService* service = nullptr;
                while ((service = OSDynamicCast(IOService, iter->getNextObject())) != nullptr) {
                    IOPCIDevice* pci = OSDynamicCast(IOPCIDevice, service);
                    if (pci == nullptr) {
                        continue;
                    }
                    UInt32 vendor = WIOKit::readPCIConfigValue(pci, WIOKit::kIOPCIConfigVendorID);
                    UInt32 device = WIOKit::readPCIConfigValue(pci, WIOKit::kIOPCIConfigDeviceID);
                    if (vendor == kAmdVendorId && (device == kRenoirGreenSardineId1 || device == kRenoirGreenSardineId2)) {
                        UInt16 curVen = static_cast<UInt16>(WIOKit::readPCIConfigValue(pci, WIOKit::kIOPCIConfigSubSystemVendorID));
                        UInt16 curSys = static_cast<UInt16>(WIOKit::readPCIConfigValue(pci, WIOKit::kIOPCIConfigSubSystemID));
                        if (snapFilterVen && curVen != snapTargetVen) {
                            continue;
                        }
                        if (snapFilterSys && curSys != snapTargetSys) {
                            continue;
                        }
                        matchedPci = pci;
                        devId = device;
                        subVen = curVen;
                        subSys = curSys;
                        apertureMB = detectIgpuApertureMB(pci);
                        break;
                    }
                }
                iter->release();
            }
        }
    }

    if (allowRegistryProps && snapGfxAccel && snapMask != kFeatNone) {
        OSDictionary* accelMatch = IOService::serviceMatching("IOAccelerator");
        if (accelMatch != nullptr) {
            OSIterator* iter = IOService::getMatchingServices(accelMatch);
            accelMatch->release();
            if (iter != nullptr) {
                IOService* service = nullptr;
                while ((service = OSDynamicCast(IOService, iter->getNextObject())) != nullptr) {
                    UInt32 curDev = 0;
                    UInt16 curVen = 0;
                    UInt16 curSys = 0;
                    IOPCIDevice* pci = findAmdRenoirParentPci(service, curDev, curVen, curSys);
                    if (pci == nullptr) {
                        continue;
                    }
                    if (snapFilterVen && curVen != snapTargetVen) {
                        continue;
                    }
                    if (snapFilterSys && curSys != snapTargetSys) {
                        continue;
                    }
                    populateAcceleratorNodeProperties(service, curDev, apertureMB);
                    tunedAccels++;
                    if (snapFastBoot) {
                        break;
                    }
                }
                iter->release();
            }
        }
    }

    (void)forceReapply;
    (void)snapSmooth;
    (void)snapMetal;
    (void)snapPower;
    (void)snapThermal;
    (void)snapAmoled;
    (void)snapBattery;
    (void)snapGfxHacks;

    if (gOptLock != nullptr) {
        IORecursiveLockLock(gOptLock);
    }

    if (allowRegistryProps && gActiveFeatureMask != kFeatNone) {
        clearDisabledFeaturePropertiesLocked();
    }

    if (matchedPci != nullptr) {
        gMatchedDeviceId = devId;
        gMatchedSubVendor = subVen;
        gMatchedSubSystem = subSys;
        gDetectedAperture = apertureMB;
        gConnCount = connCount;
        optAppliedTuning = true;
    }
    if (allowRegistryProps && snapGfxAccel) {
        gAccelNodeCount = tunedAccels;
        optAppliedAccel = (tunedAccels > 0);
    }
    gBootApplyUs = getCurrentTimeMicros() - startUs;
    syncServiceStatusNode();

    if (gOptLock != nullptr) {
        IORecursiveLockUnlock(gOptLock);
    }
}

static void scheduleAsyncRegistrySync(bool forceReapply) {
    thread_t newThread = THREAD_NULL;
    kern_return_t kr = kernel_thread_start(
        applyRegistryHintsWorker,
        forceReapply ? reinterpret_cast<void*>(1) : nullptr,
        &newThread
    );
    if (kr == KERN_SUCCESS && newThread != THREAD_NULL) {
        thread_deallocate(newThread);
    } else {
        // Fallback if thread creation isn't available yet: only update status node safely
        if (gOptLock != nullptr) {
            IORecursiveLockLock(gOptLock);
        }
        syncServiceStatusNode();
        if (gOptLock != nullptr) {
            IORecursiveLockUnlock(gOptLock);
        }
    }
}

static void applyFramebufferAndIgpuHints(bool forceReapply = false) {
    if (gOptLock != nullptr) {
        IORecursiveLockLock(gOptLock);
    }
    if (gActiveFeatureMask == kFeatNone) {
        gAccelNodeCount = 0;
        optAppliedAccel = false;
        optAppliedTuning = false;
        syncServiceStatusNode();
        if (gOptLock != nullptr) {
            IORecursiveLockUnlock(gOptLock);
        }
        return;
    }
    syncServiceStatusNode();
    if (gOptLock != nullptr) {
        IORecursiveLockUnlock(gOptLock);
    }

    // Run non-blocking PCI/GPU detection on a detached kernel thread so sysctl writes
    // and WindowServer rendering never stall.
    scheduleAsyncRegistrySync(forceReapply);
}
void nredOptProcessKext(void*, KernelPatcher& patcher, size_t id, mach_vm_address_t slide, size_t size) {
    if (gOptLock != nullptr) {
        IORecursiveLockLock(gOptLock);
    }
    gKextHookHits++;
    if (optVerboseLogs) {
        DBGLOG("NRedOpt", "NootedRed kext hook hit #%llu (id=%zu slide=0x%llx size=%zu)",
               gKextHookHits, id, static_cast<unsigned long long>(slide), size);
    }
    bool skipScan = (optAppliedTuning && optAppliedAccel);
    if (gOptLock != nullptr) {
        IORecursiveLockUnlock(gOptLock);
    }

    if (!skipScan) {
        if (gActiveFeatureMask != kFeatNone) {
        if (gActiveFeatureMask != kFeatNone) {
        scheduleAsyncRegistrySync(false);
    }
    }
    }
}

static const char* kBootargOff[] = {
    "-NRedOptOff"
};

static const char* kBootargDebug[] = {
    "-NRedOptVerbose"
};

static const char* kBootargBeta[] = {
    "-NRedOptBeta"
};

static KernelPatcher::KextInfo kTargetKexts[] = {
    { "org.ChefKiss.NootedRed", nullptr, 0, {}, {}, KernelPatcher::KextInfo::Unloaded }
};

PluginConfiguration ADDPR(config) {
    xStringify(PRODUCT_NAME),
    parseModuleVersion(xStringify(MODULE_VERSION)),
    LiluAPI::AllowNormal | LiluAPI::AllowInstallerRecovery | LiluAPI::AllowSafeMode,
    kBootargOff,
    arrsize(kBootargOff),
    kBootargDebug,
    arrsize(kBootargDebug),
    kBootargBeta,
    arrsize(kBootargBeta),
    KernelVersion::Catalina,
    KernelVersion::Tahoe,
    []() {
        resolveDynamicBootArgs();
        if (checkKernelArgument("-NRedOptOff")) {
            return;
        }
        if (checkKernelArgument("-NRedOptEnableKextHook") && !checkKernelArgument("-NRedOptSkipKextHook")) {
            lilu.onKextLoadForce(
                kTargetKexts,
                arrsize(kTargetKexts),
                [](void* user, KernelPatcher& patcher, size_t id, mach_vm_address_t slide, size_t size) {
                    nredOptProcessKext(user, patcher, id, slide, size);
                },
                nullptr
            );
        }
    }
};
void NRedOptService::updateStatusNode(
    bool igpuMatched,
    UInt32 deviceId,
    UInt16 subVendorId,
    UInt16 subSystemId,
    UInt64 apertureMB,
    IOItemCount connections,
    UInt64 accelNodes,
    UInt64 applyCount,
    UInt64 wakeCount
) {
    OSDictionary* statusDict = OSDictionary::withCapacity(34);
    if (statusDict == nullptr) {
        return;
    }

    OSString* versionStr = OSString::withCString(xStringify(MODULE_VERSION));
    if (versionStr != nullptr) {
        statusDict->setObject("Version", versionStr);
        versionStr->release();
    }

    OSString* profileStr = OSString::withCString(gActiveProfileName);
    if (profileStr != nullptr) {
        statusDict->setObject("ActiveProfile", profileStr);
        profileStr->release();
    }

    OSString* asicStr = OSString::withCString(amdAsicNameForDevice(deviceId));
    if (asicStr != nullptr) {
        statusDict->setObject("AmdAsicFamily", asicStr);
        asicStr->release();
    }

    char filterStr[32];
    formatFilterSummary(filterStr, sizeof(filterStr));
    OSString* filterObj = OSString::withCString(filterStr);
    if (filterObj != nullptr) {
        statusDict->setObject("BoardSubsysFilter", filterObj);
        filterObj->release();
    }

    OSNumber* maskNum = OSNumber::withNumber(static_cast<UInt64>(gActiveFeatureMask), 32);
    if (maskNum != nullptr) {
        statusDict->setObject("ActiveFeatureMask", maskNum);
        maskNum->release();
    }

    statusDict->setObject("Enabled", (gActiveFeatureMask != kFeatNone) ? kOSBooleanTrue : kOSBooleanFalse);
    statusDict->setObject("Active", igpuMatched ? kOSBooleanTrue : kOSBooleanFalse);
    statusDict->setObject("GfxAccelHintsEnabled", optGfxAccelHints ? kOSBooleanTrue : kOSBooleanFalse);
    statusDict->setObject("Smooth60Hz", optSmooth60Hz ? kOSBooleanTrue : kOSBooleanFalse);
    statusDict->setObject("MetalSafeGuard", optMetalSafe ? kOSBooleanTrue : kOSBooleanFalse);
    statusDict->setObject("SleepFixEnabled", optSleepFix ? kOSBooleanTrue : kOSBooleanFalse);
    statusDict->setObject("PowerHintsEnabled", optPowerHints ? kOSBooleanTrue : kOSBooleanFalse);
    statusDict->setObject("ThermalMgmtEnabled", optThermalMgmt ? kOSBooleanTrue : kOSBooleanFalse);
    statusDict->setObject("FastBootEnabled", optFastBoot ? kOSBooleanTrue : kOSBooleanFalse);
    statusDict->setObject("AmoledToneEnabled", optAmoledColor ? kOSBooleanTrue : kOSBooleanFalse);
    statusDict->setObject("BatterySaveEnabled", optBatterySave ? kOSBooleanTrue : kOSBooleanFalse);
    statusDict->setObject("GfxHacksEnabled", optGfxHacks ? kOSBooleanTrue : kOSBooleanFalse);
    statusDict->setObject("VerboseLogging", optVerboseLogs ? kOSBooleanTrue : kOSBooleanFalse);

    OSNumber* satNum = OSNumber::withNumber(optAmoledColor ? kAmoledSaturationPct : 100ULL, 32);
    if (satNum != nullptr) {
        statusDict->setObject("AmoledSaturationPct", satNum);
        satNum->release();
    }

    OSNumber* conNum = OSNumber::withNumber(optAmoledColor ? kAmoledContrastPct : 100ULL, 32);
    if (conNum != nullptr) {
        statusDict->setObject("AmoledContrastPct", conNum);
        conNum->release();
    }

    OSNumber* gamNum = OSNumber::withNumber(optAmoledColor ? kAmoledGammaTenths : 22ULL, 32);
    if (gamNum != nullptr) {
        statusDict->setObject("AmoledGammaCurveTenths", gamNum);
        gamNum->release();
    }

    OSNumber* battMwNum = OSNumber::withNumber(optBatterySave ? kBatteryIdlePowerMW : 0ULL, 32);
    if (battMwNum != nullptr) {
        statusDict->setObject("BatteryIdleTargetMW", battMwNum);
        battMwNum->release();
    }

    OSNumber* battTempNum = OSNumber::withNumber(optBatterySave ? kBatteryTargetTempC : 0ULL, 32);
    if (battTempNum != nullptr) {
        statusDict->setObject("BatteryThermalCapC", battTempNum);
        battTempNum->release();
    }

    OSNumber* battCapNum = OSNumber::withNumber(optBatterySave ? kBatteryMaxFreqCapPct : 100ULL, 32);
    if (battCapNum != nullptr) {
        statusDict->setObject("BatteryMaxFreqCapPct", battCapNum);
        battCapNum->release();
    }

    OSNumber* gfxQueueNum = OSNumber::withNumber(optGfxHacks ? gShaderQueueDepthOverride : 2ULL, 32);
    if (gfxQueueNum != nullptr) {
        statusDict->setObject("GfxShaderQueueDepth", gfxQueueNum);
        gfxQueueNum->release();
    }

    OSNumber* gfxTileNum = OSNumber::withNumber(optGfxHacks ? gTileCacheMbOverride : 0ULL, 32);
    if (gfxTileNum != nullptr) {
        statusDict->setObject("GfxTileCacheMB", gfxTileNum);
        gfxTileNum->release();
    }

    OSNumber* gfxSdmaNum = OSNumber::withNumber(optGfxHacks ? gSdmaBurstKbOverride : 0ULL, 32);
    if (gfxSdmaNum != nullptr) {
        statusDict->setObject("GfxSdmaBurstKB", gfxSdmaNum);
        gfxSdmaNum->release();
    }

    OSNumber* gfxVcnNum = OSNumber::withNumber(optGfxHacks ? kGfxVcnSliceCount : 1ULL, 32);
    if (gfxVcnNum != nullptr) {
        statusDict->setObject("GfxVcnSliceCount", gfxVcnNum);
        gfxVcnNum->release();
    }

    OSNumber* applyUsNum = OSNumber::withNumber(gBootApplyUs, 64);
    if (applyUsNum != nullptr) {
        statusDict->setObject("LastApplyDurationUs", applyUsNum);
        applyUsNum->release();
    }

    OSNumber* tctlTargetNum = OSNumber::withNumber(optThermalMgmt ? kThermalTargetTctlC : 0ULL, 32);
    if (tctlTargetNum != nullptr) {
        statusDict->setObject("ThermalTargetTctlC", tctlTargetNum);
        tctlTargetNum->release();
    }

    OSNumber* tctlThrottleNum = OSNumber::withNumber(optThermalMgmt ? kThermalThrottleC : 0ULL, 32);
    if (tctlThrottleNum != nullptr) {
        statusDict->setObject("ThermalThrottleC", tctlThrottleNum);
        tctlThrottleNum->release();
    }

    OSNumber* stapmNum = OSNumber::withNumber(optThermalMgmt ? kThermalSustainedW : 0ULL, 32);
    if (stapmNum != nullptr) {
        statusDict->setObject("ThermalSustainedW", stapmNum);
        stapmNum->release();
    }

    OSNumber* devNum = OSNumber::withNumber(static_cast<UInt64>(deviceId), 32);
    if (devNum != nullptr) {
        statusDict->setObject("MatchedDeviceID", devNum);
        devNum->release();
    }

    OSNumber* subVenNum = OSNumber::withNumber(static_cast<UInt64>(subVendorId), 32);
    if (subVenNum != nullptr) {
        statusDict->setObject("MatchedSubVendorID", subVenNum);
        subVenNum->release();
    }

    OSNumber* subDevNum = OSNumber::withNumber(static_cast<UInt64>(subSystemId), 32);
    if (subDevNum != nullptr) {
        statusDict->setObject("MatchedSubSystemID", subDevNum);
        subDevNum->release();
    }

    OSNumber* vramNum = OSNumber::withNumber(kRyzenUmaBudgetMB, 64);
    if (vramNum != nullptr) {
        statusDict->setObject("VRAMBudgetMB", vramNum);
        vramNum->release();
    }

    OSNumber* apNum = OSNumber::withNumber(apertureMB, 64);
    if (apNum != nullptr) {
        statusDict->setObject("DetectedApertureMB", apNum);
        apNum->release();
    }

    OSNumber* connNum = OSNumber::withNumber(static_cast<UInt64>(connections), 64);
    if (connNum != nullptr) {
        statusDict->setObject("ConnectionCount", connNum);
        connNum->release();
    }

    OSNumber* accelNum = OSNumber::withNumber(accelNodes, 64);
    if (accelNum != nullptr) {
        statusDict->setObject("TunedAcceleratorNodes", accelNum);
        accelNum->release();
    }

    OSNumber* hookNum = OSNumber::withNumber(gKextHookHits, 64);
    if (hookNum != nullptr) {
        statusDict->setObject("NootedRedHookHits", hookNum);
        hookNum->release();
    }

    OSNumber* skipNum = OSNumber::withNumber(gFilteredSkips, 64);
    if (skipNum != nullptr) {
        statusDict->setObject("FilteredSkips", skipNum);
        skipNum->release();
    }

    OSNumber* applyNum = OSNumber::withNumber(applyCount, 64);
    if (applyNum != nullptr) {
        statusDict->setObject("ApplyCount", applyNum);
        applyNum->release();
    }

    OSNumber* wakeNum = OSNumber::withNumber(wakeCount, 64);
    if (wakeNum != nullptr) {
        statusDict->setObject("WakeReapplyCount", wakeNum);
        wakeNum->release();
    }

    OSNumber* battHitsNum = OSNumber::withNumber(gBatterySaveHits, 64);
    if (battHitsNum != nullptr) {
        statusDict->setObject("BatterySaveHits", battHitsNum);
        battHitsNum->release();
    }

    OSNumber* pwrEvNum = OSNumber::withNumber(gPowerStateChanges, 64);
    if (pwrEvNum != nullptr) {
        statusDict->setObject("PowerStateChanges", pwrEvNum);
        pwrEvNum->release();
    }

    OSNumber* hackHitsNum = OSNumber::withNumber(gGfxHackProfileHits, 64);
    if (hackHitsNum != nullptr) {
        statusDict->setObject("GfxHackProfileHits", hackHitsNum);
        hackHitsNum->release();
    }

    setProperty("NRedOptStatus", statusDict);
    statusDict->release();
}

bool NRedOptService::init(OSDictionary* dictionary) {
    if (!super::init(dictionary)) {
        return false;
    }

    if (gOptLock == nullptr) {
        gOptLock = IORecursiveLockAlloc();
    }

    resolveDynamicBootArgs();

    char filterStr[32];
    formatFilterSummary(filterStr, sizeof(filterStr));

    SYSLOG("NRedOpt", "Loaded NootedRedOpt state=%s (mask=0x%03x gfxAccel=%d smooth60=%d metalSafe=%d sleepFix=%d powerHints=%d thermal=%d fastBoot=%d amoled=%d subsysFilter=%s verbose=%d)",
           gActiveProfileName, static_cast<unsigned int>(gActiveFeatureMask),
           optGfxAccelHints ? 1 : 0, optSmooth60Hz ? 1 : 0, optMetalSafe ? 1 : 0,
           optSleepFix ? 1 : 0, optPowerHints ? 1 : 0, optThermalMgmt ? 1 : 0,
           optFastBoot ? 1 : 0, optAmoledColor ? 1 : 0, filterStr, optVerboseLogs ? 1 : 0);
    return true;
}

void NRedOptService::free() {
    if (gOptLock != nullptr) {
        IORecursiveLockFree(gOptLock);
        gOptLock = nullptr;
    }
    super::free();
}

IOService* NRedOptService::probe(IOService* provider, SInt32* score) {
    if (checkKernelArgument("-NRedOptOff")) {
        return nullptr;
    }
    return super::probe(provider, score);
}

bool NRedOptService::start(IOService* provider) {
    if (!super::start(provider)) {
        return false;
    }

    if (gOptLock != nullptr) {
        IORecursiveLockLock(gOptLock);
    }
    gService = this;
    registerNredOptSysctl();
    refreshSysctlSnapshot();
    if (gOptLock != nullptr) {
        IORecursiveLockUnlock(gOptLock);
    }

    updateStatusNode(
        optAppliedTuning,
        gMatchedDeviceId,
        gMatchedSubVendor,
        gMatchedSubSystem,
        gDetectedAperture,
        gConnCount,
        gAccelNodeCount,
        gApplyCount,
        gWakeCount
    );

    PMinit();
    provider->joinPMtree(this);
    registerPowerDriver(this, kPowerStates, kNRedOptPowerStates);

    applyFramebufferAndIgpuHints(false);

    OSDictionary* fbMatch = IOService::serviceMatching("IOFramebuffer");
    if (fbMatch != nullptr) {
        IOService::addMatchingNotification(
            gIOMatchedNotification,
            fbMatch,
            [](void*, void*, IOService*, IONotifier*) -> bool {
                if (optAppliedTuning && optAppliedAccel) {
                    return true;
                }
                applyFramebufferAndIgpuHints(false);
                return true;
            },
            nullptr
        );
        fbMatch->release();
    }

    OSDictionary* accelMatch = IOService::serviceMatching("IOAccelerator");
    if (accelMatch != nullptr) {
        IOService::addMatchingNotification(
            gIOMatchedNotification,
            accelMatch,
            [](void*, void*, IOService*, IONotifier*) -> bool {
                if (optAppliedAccel) {
                    return true;
                }
                applyFramebufferAndIgpuHints(false);
                return true;
            },
            nullptr
        );
        accelMatch->release();
    }

    registerService();
    return true;
}

IOReturn NRedOptService::setPowerState(unsigned long powerStateOrdinal, IOService* whatDevice) {
    if (gOptLock != nullptr) {
        IORecursiveLockLock(gOptLock);
    }
    gPowerStateChanges++;
    if (powerStateOrdinal == kNRedOptPowerStateOff && gActiveFeatureMask != kFeatNone && optBatterySave) {
        gBatterySaveHits++;
    } else if (powerStateOrdinal == kNRedOptPowerStateOn && gActiveFeatureMask != kFeatNone && optSleepFix) {
        gWakeCount++;
    }
    syncServiceStatusNode();
    if (gOptLock != nullptr) {
        IORecursiveLockUnlock(gOptLock);
    }
    return super::setPowerState(powerStateOrdinal, whatDevice);
}

void NRedOptService::stop(IOService* provider) {
    if (gOptLock != nullptr) {
        IORecursiveLockLock(gOptLock);
    }
    unregisterNredOptSysctl();
    releaseCachedRegistryRefsLocked();
    if (gService == this) {
        gService = nullptr;
    }
    if (gOptLock != nullptr) {
        IORecursiveLockUnlock(gOptLock);
    }

    PMstop();
    super::stop(provider);
}
