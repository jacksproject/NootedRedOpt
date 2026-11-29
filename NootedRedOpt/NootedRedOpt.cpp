// NootedRedOpt.cpp
// Standalone companion kext that applies 60Hz, 512MB UMA, IOAccelerator/Metal, display connection,
// and wake-state smoothness hints for AMD Ryzen 7 7730U (Renoir / Green Sardine 0x15E7 / 0x1638)
// on macOS Tahoe, exposing both an IORegistry status node (NRedOptStatus) and a read-only sysctl node
// (debug.nredopt), with optional PCI subsystem vendor/device filtering.
// Copyright (c) 2026 Shahin Sharkar

#include "NootedRedOpt.hpp"

#define super IOService

OSDefineMetaClassAndStructors(NRedOptService, IOService)

static constexpr UInt16 kRenoirGreenSardineId1 = 0x15E7;
static constexpr UInt16 kRenoirGreenSardineId2 = 0x1638;
static constexpr UInt32 kAmdVendorId           = 0x1002;
static constexpr UInt64 kRyzenUmaBudgetMB      = 512ULL;
static constexpr IOSelect kOptRefreshAttr      = 'refr';

enum {
    kNRedOptPowerStateOff = 0,
    kNRedOptPowerStateOn  = 1,
    kNRedOptPowerStates   = 2
};

static IOPMPowerState kPowerStates[kNRedOptPowerStates] = {
    { kIOPMPowerStateVersion1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 },
    { kIOPMPowerStateVersion1, kIOPMPowerOn, kIOPMPowerOn, kIOPMPowerOn, 0, 0, 0, 0, 0, 0, 0, 0 }
};

static bool optSmooth60Hz        = false;
static bool optVerboseLogs       = false;
static bool optNoSleepFix        = false;
static bool optNoPowerHints      = false;
static bool optMetalSafe         = false;
static bool optNoGfxAccelHints   = false;
static bool optAppliedTuning     = false;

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
static IORecursiveLock* gOptLock = nullptr;
static NRedOptService* gService  = nullptr;

static char gSysctlStatusBuf[540] = "version=1.0.0 active=0 arch=Renoir/GreenSardine device=0x0000 subsys=0x0000:0x0000 filter_sub=none vram_mb=512 aperture_mb=0 conns=0 accel_nodes=0 gfx_accel=1 smooth60=0 metalsafe=0 sleepfix=1 powerhints=1 hooks=0 skipped=0 applies=0 wakes=0";
static bool gSysctlRegistered     = false;

static const char* amdAsicNameForDevice(UInt32 deviceId) {
    if (deviceId == kRenoirGreenSardineId1 || deviceId == kRenoirGreenSardineId2) {
        return "Renoir/GreenSardine";
    }
    return "AMD-GFX9";
}

static bool parseBootArgHex16(const char* prefix, UInt16& outVal) {
    char argBuf[64];
    if (!PE_parse_boot_argn(prefix, argBuf, sizeof(argBuf))) {
        return false;
    }

    const char* p = argBuf;
    if (p[0] == '=') {
        p++;
    }
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        p += 2;
    }
    if (*p == '\0') {
        return false;
    }

    UInt32 parsed = 0;
    bool anyDigit = false;
    while (*p != '\0') {
        char c = *p++;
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
        parsed = (parsed << 4) | nibble;
        if (parsed > 0xFFFFU) {
            return false;
        }
    }

    if (!anyDigit) {
        return false;
    }

    outVal = static_cast<UInt16>(parsed & 0xFFFFU);
    return true;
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

    return sysctl_handle_string(oidp, snapshot, sizeof(snapshot), req);
}

SYSCTL_PROC(
    _debug,
    OID_AUTO,
    nredopt,
    CTLTYPE_STRING | CTLFLAG_RD | CTLFLAG_LOCKED,
    nullptr,
    0,
    nredOptSysctlHandler,
    "A",
    "NootedRedOpt AMD Ryzen 7 7730U runtime status and telemetry"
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

    snprintf(
        gSysctlStatusBuf,
        sizeof(gSysctlStatusBuf),
        "version=%s active=%d arch=%s device=0x%04x subsys=0x%04x:0x%04x filter_sub=%s vram_mb=%llu aperture_mb=%llu conns=%u accel_nodes=%llu gfx_accel=%d smooth60=%d metalsafe=%d sleepfix=%d powerhints=%d hooks=%llu skipped=%llu applies=%llu wakes=%llu",
        xStringify(MODULE_VERSION),
        optAppliedTuning ? 1 : 0,
        amdAsicNameForDevice(gMatchedDeviceId),
        static_cast<unsigned int>(gMatchedDeviceId),
        static_cast<unsigned int>(gMatchedSubVendor),
        static_cast<unsigned int>(gMatchedSubSystem),
        filterStr,
        kRyzenUmaBudgetMB,
        gDetectedAperture,
        static_cast<unsigned int>(gConnCount),
        gAccelNodeCount,
        optNoGfxAccelHints ? 0 : 1,
        optSmooth60Hz ? 1 : 0,
        optMetalSafe ? 1 : 0,
        optNoSleepFix ? 0 : 1,
        optNoPowerHints ? 0 : 1,
        gKextHookHits,
        gFilteredSkips,
        gApplyCount,
        gWakeCount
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

static UInt64 applyAmdAcceleratorHints(UInt64 apertureMB) {
    if (optNoGfxAccelHints) {
        return 0;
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

        tunedAccelerators++;

        OSString* asicStr = OSString::withCString(amdAsicNameForDevice(devId));
        if (asicStr != nullptr) {
            service->setProperty("NRedOpt,AmdAsicFamily", asicStr);
            asicStr->release();
        }

        // Smoothness and low-memory Metal/WindowServer hints for AMD GFX9 (512MB UMA)
        service->setProperty("NRedOpt,GfxAccelTuned", kOSBooleanTrue);
        service->setProperty("NRedOpt,IOAccelSmoothScheduling", kOSBooleanTrue);
        service->setProperty("NRedOpt,QuartzExtremePreferred", kOSBooleanTrue);
        service->setProperty("NRedOpt,MetalLowMemPacing", kOSBooleanTrue);
        service->setProperty("NRedOpt,MetalCommandQueueDepth", 2ULL, 32);
        service->setProperty("NRedOpt,ShaderCacheCoalesceHint", kOSBooleanTrue);
        service->setProperty("NRedOpt,SurfacePurgeThresholdMB", 384ULL, 64);
        service->setProperty("NRedOpt,VRAMBudgetMB", kRyzenUmaBudgetMB, 64);
        service->setProperty("NRedOpt,DetectedApertureMB", apertureMB, 64);
        service->setProperty("NRedOpt,AmdMetalBatchGuard", optMetalSafe ? kOSBooleanTrue : kOSBooleanFalse);
        service->setProperty("NRedOpt,VSyncFramePacing60Hz", optSmooth60Hz ? kOSBooleanTrue : kOSBooleanFalse);

        if (optVerboseLogs) {
            DBGLOG("NRedOpt", "Applied IOAccelerator smoothness hints on %s (dev=0x%04x aperture=%lluMB metalSafe=%d smooth60=%d)",
                   service->getName(), devId, apertureMB, optMetalSafe ? 1 : 0, optSmooth60Hz ? 1 : 0);
        }
    }

    iter->release();
    return tunedAccelerators;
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

static void applyFramebufferAndIgpuHints(bool forceReapply = false) {
    if (gOptLock != nullptr) {
        IORecursiveLockLock(gOptLock);
    }

    if (optAppliedTuning && !forceReapply) {
        UInt64 latestAccel = applyAmdAcceleratorHints(gDetectedAperture);
        if (latestAccel > 0) {
            gAccelNodeCount = latestAccel;
        }
        syncServiceStatusNode();
        if (gOptLock != nullptr) {
            IORecursiveLockUnlock(gOptLock);
        }
        return;
    }

    OSDictionary* matching = IOService::serviceMatching("IOFramebuffer");
    if (matching == nullptr) {
        SYSLOG("NRedOpt", "Failed to create IOFramebuffer matching dictionary");
        if (gOptLock != nullptr) {
            IORecursiveLockUnlock(gOptLock);
        }
        return;
    }

    OSIterator* iter = IOService::getMatchingServices(matching);
    matching->release();
    if (iter == nullptr) {
        if (optVerboseLogs) {
            DBGLOG("NRedOpt", "No IOFramebuffer services available yet");
        }
        syncServiceStatusNode();
        if (gOptLock != nullptr) {
            IORecursiveLockUnlock(gOptLock);
        }
        return;
    }

    bool matchedAnyIgpu = false;
    IOService* service = nullptr;
    while ((service = OSDynamicCast(IOService, iter->getNextObject())) != nullptr) {
        IOFramebuffer* fb = OSDynamicCast(IOFramebuffer, service);
        if (fb == nullptr) {
            continue;
        }

        UInt32 matchedDeviceId = 0;
        UInt16 subVendorId     = 0;
        UInt16 subSystemId     = 0;
        IOPCIDevice* matchedPci = findAmdRenoirParentPci(fb, matchedDeviceId, subVendorId, subSystemId);

        if (matchedPci == nullptr) {
            continue;
        }

        if (!passesBoardFilter(matchedDeviceId, subVendorId, subSystemId, true)) {
            continue;
        }

        matchedAnyIgpu = true;
        UInt64 apertureMB = detectIgpuApertureMB(matchedPci);
        IOItemCount connCount = countActiveFramebufferConnections(fb);

        gMatchedDeviceId  = matchedDeviceId;
        gMatchedSubVendor = subVendorId;
        gMatchedSubSystem = subSystemId;
        gDetectedAperture = apertureMB;
        gConnCount        = connCount;

        OSString* asicStr = OSString::withCString(amdAsicNameForDevice(matchedDeviceId));
        if (!optNoPowerHints) {
            matchedPci->setProperty("NRedOpt,PCIePowerManaged", kOSBooleanTrue);
            matchedPci->setProperty("NRedOpt,PowerBudgetHintMB", kRyzenUmaBudgetMB, 64);
            matchedPci->setProperty("NRedOpt,AmdDpmHint", kOSBooleanTrue);
            matchedPci->setProperty("NRedOpt,AmdUmaLocked512MB", kOSBooleanTrue);
            matchedPci->setProperty("NRedOpt,AmdGFX9ClockCapHint", kOSBooleanTrue);
            matchedPci->setProperty("NRedOpt,AmdCStateSafeHint", kOSBooleanTrue);
        }
        if (!optNoGfxAccelHints) {
            matchedPci->setProperty("NRedOpt,AmdGfxAccelEnabled", kOSBooleanTrue);
            matchedPci->setProperty("NRedOpt,AmdSdmaQueueSmoothHint", kOSBooleanTrue);
            matchedPci->setProperty("NRedOpt,AmdGttDynamicPoolHint", kOSBooleanTrue);
        }
        matchedPci->setProperty("NRedOpt,SubSystemVendorID", static_cast<UInt64>(subVendorId), 32);
        matchedPci->setProperty("NRedOpt,SubSystemDeviceID", static_cast<UInt64>(subSystemId), 32);
        matchedPci->setProperty("NRedOpt,DetectedApertureMB", apertureMB, 64);
        matchedPci->setProperty("NRedOpt,VRAMBudgetMB", kRyzenUmaBudgetMB, 64);
        if (asicStr != nullptr) {
            matchedPci->setProperty("NRedOpt,AmdAsicFamily", asicStr);
        }

        fb->setProperty("NRedOpt,60HzSmooth", optSmooth60Hz ? kOSBooleanTrue : kOSBooleanFalse);
        fb->setProperty("NRedOpt,InternalPanel60Hz", optSmooth60Hz ? kOSBooleanTrue : kOSBooleanFalse);
        fb->setProperty("NRedOpt,BacklightCurveSmooth", optSmooth60Hz ? kOSBooleanTrue : kOSBooleanFalse);
        fb->setProperty("NRedOpt,AmdVcnDecSafeHint", kOSBooleanTrue);
        fb->setProperty("NRedOpt,AmdMetalBatchGuard", optMetalSafe ? kOSBooleanTrue : kOSBooleanFalse);
        fb->setProperty("NRedOpt,AmdCursorOverlaySafe", optSmooth60Hz ? kOSBooleanTrue : kOSBooleanFalse);
        fb->setProperty("NRedOpt,AmdCompositorVSyncHint", optNoGfxAccelHints ? kOSBooleanFalse : kOSBooleanTrue);
        fb->setProperty("NRedOpt,AmdDisplaySurfaceCacheHint", optNoGfxAccelHints ? kOSBooleanFalse : kOSBooleanTrue);
        fb->setProperty("NRedOpt,SubSystemVendorID", static_cast<UInt64>(subVendorId), 32);
        fb->setProperty("NRedOpt,SubSystemDeviceID", static_cast<UInt64>(subSystemId), 32);
        fb->setProperty("NRedOpt,ConnectionCount", static_cast<UInt64>(connCount), 64);
        fb->setProperty("NRedOpt,VRAMBudgetMB", kRyzenUmaBudgetMB, 64);
        fb->setProperty("NRedOpt,DetectedApertureMB", apertureMB, 64);
        if (asicStr != nullptr) {
            fb->setProperty("NRedOpt,AmdAsicFamily", asicStr);
            asicStr->release();
        }

        if (optSmooth60Hz) {
            for (IOIndex idx = 0; idx < static_cast<IOIndex>(connCount); idx++) {
                uintptr_t currentAttr = 0;
                if (fb->getAttributeForConnection(idx, kOptRefreshAttr, &currentAttr) == kIOReturnSuccess) {
                    if (optVerboseLogs) {
                        DBGLOG("NRedOpt", "AMD %s (0x%04x subsys 0x%04x:0x%04x) FB %p conn %u attr 'refr'=0x%lx aperture=%lluMB",
                               amdAsicNameForDevice(matchedDeviceId), matchedDeviceId, subVendorId, subSystemId, fb,
                               static_cast<unsigned int>(idx), currentAttr, apertureMB);
                    }
                }
            }
        }
    }

    UInt64 tunedAccelerators = applyAmdAcceleratorHints(gDetectedAperture);
    if (tunedAccelerators > 0) {
        gAccelNodeCount = tunedAccelerators;
    }

    if (matchedAnyIgpu) {
        optAppliedTuning = true;
        gApplyCount++;
    }

    syncServiceStatusNode();
    iter->release();

    if (gOptLock != nullptr) {
        IORecursiveLockUnlock(gOptLock);
    }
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
    if (gOptLock != nullptr) {
        IORecursiveLockUnlock(gOptLock);
    }

    applyFramebufferAndIgpuHints(false);
}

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
    OSDictionary* statusDict = OSDictionary::withCapacity(21);
    if (statusDict == nullptr) {
        return;
    }

    OSString* versionStr = OSString::withCString(xStringify(MODULE_VERSION));
    if (versionStr != nullptr) {
        statusDict->setObject("Version", versionStr);
        versionStr->release();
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

    statusDict->setObject("Active", igpuMatched ? kOSBooleanTrue : kOSBooleanFalse);
    statusDict->setObject("GfxAccelHintsEnabled", optNoGfxAccelHints ? kOSBooleanFalse : kOSBooleanTrue);
    statusDict->setObject("Smooth60Hz", optSmooth60Hz ? kOSBooleanTrue : kOSBooleanFalse);
    statusDict->setObject("MetalSafeGuard", optMetalSafe ? kOSBooleanTrue : kOSBooleanFalse);
    statusDict->setObject("SleepFixEnabled", optNoSleepFix ? kOSBooleanFalse : kOSBooleanTrue);
    statusDict->setObject("PowerHintsEnabled", optNoPowerHints ? kOSBooleanFalse : kOSBooleanTrue);
    statusDict->setObject("VerboseLogging", optVerboseLogs ? kOSBooleanTrue : kOSBooleanFalse);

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

    optSmooth60Hz      = checkKernelArgument("-NRedOptSmooth");
    optVerboseLogs     = checkKernelArgument("-NRedOptVerbose");
    optNoSleepFix      = checkKernelArgument("-NRedOptNoSleepFix");
    optNoPowerHints    = checkKernelArgument("-NRedOptNoPowerHints");
    optMetalSafe       = checkKernelArgument("-NRedOptMetalSafe");
    optNoGfxAccelHints = checkKernelArgument("-NRedOptNoGfxAccel");
    optFilterSubVendor = parseBootArgHex16("-NRedOptSubVendor", optTargetSubVendor);
    optFilterSubSystem = parseBootArgHex16("-NRedOptSubSystem", optTargetSubSystem);

    char filterStr[32];
    formatFilterSummary(filterStr, sizeof(filterStr));

    SYSLOG("NRedOpt", "Loaded NootedRedOpt for AMD Ryzen 7 7730U (gfxAccel=%d, smooth60Hz=%d, metalSafe=%d, subsysFilter=%s, verbose=%d, sleepFix=%d, powerHints=%d)",
           optNoGfxAccelHints ? 0 : 1, optSmooth60Hz ? 1 : 0, optMetalSafe ? 1 : 0, filterStr, optVerboseLogs ? 1 : 0, optNoSleepFix ? 0 : 1, optNoPowerHints ? 0 : 1);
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
    if (powerStateOrdinal == kNRedOptPowerStateOn && !optNoSleepFix) {
        if (gOptLock != nullptr) {
            IORecursiveLockLock(gOptLock);
        }
        gWakeCount++;
        if (gOptLock != nullptr) {
            IORecursiveLockUnlock(gOptLock);
        }
        if (optVerboseLogs) {
            DBGLOG("NRedOpt", "System wake detected; re-verifying AMD iGPU, IOAccelerator, and framebuffer properties");
        }
        applyFramebufferAndIgpuHints(true);
    }
    return super::setPowerState(powerStateOrdinal, whatDevice);
}

void NRedOptService::stop(IOService* provider) {
    if (gOptLock != nullptr) {
        IORecursiveLockLock(gOptLock);
    }
    unregisterNredOptSysctl();
    if (gService == this) {
        gService = nullptr;
    }
    if (gOptLock != nullptr) {
        IORecursiveLockUnlock(gOptLock);
    }

    PMstop();
    super::stop(provider);
}
