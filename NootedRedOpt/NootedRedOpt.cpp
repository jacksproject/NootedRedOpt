// NootedRedOpt.cpp
// Standalone companion kext that applies 60Hz, 512MB UMA, display connection, and wake-state hints
// for AMD Renoir / Green Sardine (0x15E7 / 0x1638) on macOS Tahoe.
// Copyright (c) 2026 Shahin Sharkar

#include "NootedRedOpt.hpp"

#define super IOService

OSDefineMetaClassAndStructors(NRedOptService, IOService)

static constexpr UInt16 kRenoirGreenSardineId1 = 0x15E7;
static constexpr UInt16 kRenoirGreenSardineId2 = 0x1638;
static constexpr UInt32 kAmdVendorId           = 0x1002;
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

static bool optSmooth60Hz      = false;
static bool optVerboseLogs     = false;
static bool optNoSleepFix      = false;
static bool optNoPowerHints    = false;
static bool optAppliedTuning   = false;
static IORecursiveLock* gOptLock = nullptr;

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

static void applyFramebufferAndIgpuHints(bool forceReapply = false) {
    if (gOptLock != nullptr) {
        IORecursiveLockLock(gOptLock);
    }

    if (optAppliedTuning && !forceReapply) {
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

        if (!optNoPowerHints) {
            matchedPci->setProperty("NRedOpt,PCIePowerManaged", kOSBooleanTrue);
            matchedPci->setProperty("NRedOpt,PowerBudgetHintMB", 512ULL, 64);
        }
        matchedPci->setProperty("NRedOpt,DetectedApertureMB", apertureMB, 64);
        matchedPci->setProperty("NRedOpt,VRAMBudgetMB", 512ULL, 64);

        fb->setProperty("NRedOpt,60HzSmooth", optSmooth60Hz ? kOSBooleanTrue : kOSBooleanFalse);
        fb->setProperty("NRedOpt,InternalPanel60Hz", optSmooth60Hz ? kOSBooleanTrue : kOSBooleanFalse);
        fb->setProperty("NRedOpt,BacklightCurveSmooth", optSmooth60Hz ? kOSBooleanTrue : kOSBooleanFalse);
        fb->setProperty("NRedOpt,ConnectionCount", static_cast<UInt64>(connCount), 64);
        fb->setProperty("NRedOpt,VRAMBudgetMB", 512ULL, 64);
        fb->setProperty("NRedOpt,DetectedApertureMB", apertureMB, 64);

        if (optSmooth60Hz) {
            for (IOIndex idx = 0; idx < static_cast<IOIndex>(connCount); idx++) {
                uintptr_t currentAttr = 0;
                if (fb->getAttributeForConnection(idx, kOptRefreshAttr, &currentAttr) == kIOReturnSuccess) {
                    if (optVerboseLogs) {
                        DBGLOG("NRedOpt", "iGPU 0x%04x FB %p conn %u attr 'refr'=0x%lx aperture=%lluMB",
                               matchedDeviceId, fb, static_cast<unsigned int>(idx), currentAttr, apertureMB);
                    }
                }
            }
        }
    }

    if (matchedAnyIgpu) {
        optAppliedTuning = true;
    }

    iter->release();

    if (gOptLock != nullptr) {
        IORecursiveLockUnlock(gOptLock);
    }
}

void nredOptProcessKext(void*, KernelPatcher&, size_t, mach_vm_address_t, size_t) {
    applyFramebufferAndIgpuHints(false);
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

    SYSLOG("NRedOpt", "Loaded NootedRedOpt (smooth60Hz=%d, verbose=%d, sleepFix=%d, powerHints=%d)",
           optSmooth60Hz ? 1 : 0, optVerboseLogs ? 1 : 0, optNoSleepFix ? 0 : 1, optNoPowerHints ? 0 : 1);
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
        if (optVerboseLogs) {
            DBGLOG("NRedOpt", "System wake detected; re-verifying iGPU and framebuffer properties");
        }
        applyFramebufferAndIgpuHints(true);
    }
    return super::setPowerState(powerStateOrdinal, whatDevice);
}

void NRedOptService::stop(IOService* provider) {
    PMstop();
    super::stop(provider);
}
