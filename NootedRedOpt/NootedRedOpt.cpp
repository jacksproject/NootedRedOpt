// NootedRedOpt.cpp
// Standalone companion kext that applies 60Hz, 512MB UMA, display connection, and wake-state hints
// for AMD Ryzen 7 7730U (Renoir / Green Sardine 0x15E7 / 0x1638) on macOS Tahoe, exposing both
// an IORegistry status node (NRedOptStatus) and a read-only sysctl node (debug.nredopt).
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
static bool optAppliedTuning     = false;
static UInt32 gMatchedDeviceId   = 0;
static UInt64 gDetectedAperture  = 0;
static IOItemCount gConnCount    = 0;
static UInt64 gApplyCount        = 0;
static UInt64 gWakeCount         = 0;
static UInt64 gKextHookHits      = 0;
static IORecursiveLock* gOptLock = nullptr;
static NRedOptService* gService  = nullptr;

static char gSysctlStatusBuf[400] = "version=1.0.0 active=0 arch=Renoir/GreenSardine device=0x0000 vram_mb=512 aperture_mb=0 conns=0 smooth60=0 metalsafe=0 sleepfix=1 powerhints=1 hooks=0 applies=0 wakes=0";
static bool gSysctlRegistered     = false;

static const char* amdAsicNameForDevice(UInt32 deviceId) {
    if (deviceId == kRenoirGreenSardineId1 || deviceId == kRenoirGreenSardineId2) {
        return "Renoir/GreenSardine";
    }
    return "AMD-GFX9";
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

static void refreshSysctlSnapshot() {
    snprintf(
        gSysctlStatusBuf,
        sizeof(gSysctlStatusBuf),
        "version=%s active=%d arch=%s device=0x%04x vram_mb=%llu aperture_mb=%llu conns=%u smooth60=%d metalsafe=%d sleepfix=%d powerhints=%d hooks=%llu applies=%llu wakes=%llu",
        xStringify(MODULE_VERSION),
        optAppliedTuning ? 1 : 0,
        amdAsicNameForDevice(gMatchedDeviceId),
        static_cast<unsigned int>(gMatchedDeviceId),
        kRyzenUmaBudgetMB,
        gDetectedAperture,
        static_cast<unsigned int>(gConnCount),
        optSmooth60Hz ? 1 : 0,
        optMetalSafe ? 1 : 0,
        optNoSleepFix ? 0 : 1,
        optNoPowerHints ? 0 : 1,
        gKextHookHits,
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

static void syncServiceStatusNode() {
    refreshSysctlSnapshot();
    if (gService != nullptr) {
        gService->updateStatusNode(
            optAppliedTuning,
            gMatchedDeviceId,
            gDetectedAperture,
            gConnCount,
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

        IORegistryEntry* entry = fb->getParentEntry(gIOServicePlane);
        IOPCIDevice* matchedPci = nullptr;
        UInt32 matchedDeviceId = 0;

        while (entry != nullptr) {
            IOPCIDevice* pci = OSDynamicCast(IOPCIDevice, entry);
            if (pci != nullptr) {
                UInt32 vendor = WIOKit::readPCIConfigValue(pci, WIOKit::kIOPCIConfigVendorID);
                UInt32 device = WIOKit::readPCIConfigValue(pci, WIOKit::kIOPCIConfigDeviceID);
                if (vendor == kAmdVendorId && (device == kRenoirGreenSardineId1 || device == kRenoirGreenSardineId2)) {
                    matchedPci = pci;
                    matchedDeviceId = device;
                    break;
                }
            }
            entry = entry->getParentEntry(gIOServicePlane);
        }

        if (matchedPci == nullptr) {
            continue;
        }

        matchedAnyIgpu = true;
        UInt64 apertureMB = detectIgpuApertureMB(matchedPci);
        IOItemCount connCount = countActiveFramebufferConnections(fb);

        gMatchedDeviceId  = matchedDeviceId;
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
                        DBGLOG("NRedOpt", "AMD %s (0x%04x) FB %p conn %u attr 'refr'=0x%lx aperture=%lluMB",
                               amdAsicNameForDevice(matchedDeviceId), matchedDeviceId, fb,
                               static_cast<unsigned int>(idx), currentAttr, apertureMB);
                    }
                }
            }
        }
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

void NRedOptService::updateStatusNode(bool igpuMatched, UInt32 deviceId, UInt64 apertureMB, IOItemCount connections, UInt64 applyCount, UInt64 wakeCount) {
    OSDictionary* statusDict = OSDictionary::withCapacity(15);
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

    statusDict->setObject("Active", igpuMatched ? kOSBooleanTrue : kOSBooleanFalse);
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

    OSNumber* hookNum = OSNumber::withNumber(gKextHookHits, 64);
    if (hookNum != nullptr) {
        statusDict->setObject("NootedRedHookHits", hookNum);
        hookNum->release();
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

    optSmooth60Hz   = checkKernelArgument("-NRedOptSmooth");
    optVerboseLogs  = checkKernelArgument("-NRedOptVerbose");
    optNoSleepFix   = checkKernelArgument("-NRedOptNoSleepFix");
    optNoPowerHints = checkKernelArgument("-NRedOptNoPowerHints");
    optMetalSafe    = checkKernelArgument("-NRedOptMetalSafe");

    SYSLOG("NRedOpt", "Loaded NootedRedOpt for AMD Ryzen 7 7730U (smooth60Hz=%d, metalSafe=%d, verbose=%d, sleepFix=%d, powerHints=%d)",
           optSmooth60Hz ? 1 : 0, optMetalSafe ? 1 : 0, optVerboseLogs ? 1 : 0, optNoSleepFix ? 0 : 1, optNoPowerHints ? 0 : 1);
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

    updateStatusNode(optAppliedTuning, gMatchedDeviceId, gDetectedAperture, gConnCount, gApplyCount, gWakeCount);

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
            DBGLOG("NRedOpt", "System wake detected; re-verifying AMD iGPU and framebuffer properties");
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
