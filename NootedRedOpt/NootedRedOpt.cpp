// NootedRedOpt.cpp
// Standalone companion kext that applies 60Hz and 512MB UMA hints for Ryzen 7 7730U (0x15E7 / 0x1638).

#include "NootedRedOpt.hpp"

#define super IOService

OSDefineMetaClassAndStructors(NRedOptService, IOService)

static constexpr UInt16 kRenoirGreenSardineId1 = 0x15E7;
static constexpr UInt16 kRenoirGreenSardineId2 = 0x1638;
static constexpr UInt32 kAmdVendorId           = 0x1002;
static constexpr IOSelect kOptRefreshAttr      = 'refr';

static bool optSmooth60Hz    = false;
static bool optVerboseLogs   = false;
static bool optAppliedTuning = false;

static void applyFramebuffer60HzHints() {
    if (optAppliedTuning) {
        return;
    }

    OSDictionary* matching = IOService::serviceMatching("IOFramebuffer");
    if (matching == nullptr) {
        SYSLOG("NRedOpt", "Failed to create IOFramebuffer matching dictionary");
        return;
    }

    OSIterator* iter = IOService::getMatchingServices(matching);
    matching->release();
    if (iter == nullptr) {
        if (optVerboseLogs) {
            DBGLOG("NRedOpt", "No IOFramebuffer services available yet");
        }
        return;
    }

    IOService* service = nullptr;
    while ((service = OSDynamicCast(IOService, iter->getNextObject())) != nullptr) {
        IOFramebuffer* fb = OSDynamicCast(IOFramebuffer, service);
        if (fb == nullptr) {
            continue;
        }

        IORegistryEntry* entry = fb->getParentEntry(gIOServicePlane);
        bool isAmdIgpu = false;
        while (entry != nullptr) {
            IOPCIDevice* pci = OSDynamicCast(IOPCIDevice, entry);
            if (pci != nullptr) {
                UInt32 vendor = WIOKit::readPCIConfigValue(pci, WIOKit::kIOPCIConfigVendorID);
                UInt32 device = WIOKit::readPCIConfigValue(pci, WIOKit::kIOPCIConfigDeviceID);
                if (vendor == kAmdVendorId && (device == kRenoirGreenSardineId1 || device == kRenoirGreenSardineId2)) {
                    isAmdIgpu = true;
                    break;
                }
            }
            entry = entry->getParentEntry(gIOServicePlane);
        }

        if (!isAmdIgpu) {
            continue;
        }

        fb->setProperty("NRedOpt,60HzSmooth", optSmooth60Hz ? kOSBooleanTrue : kOSBooleanFalse);
        fb->setProperty("NRedOpt,VRAMBudgetMB", 512ULL, 64);

        if (optSmooth60Hz) {
            uintptr_t currentAttr = 0;
            if (fb->getAttributeForConnection(0, kOptRefreshAttr, &currentAttr) == kIOReturnSuccess) {
                if (optVerboseLogs) {
                    DBGLOG("NRedOpt", "Framebuffer %p connection 0 refresh attr 'refr': 0x%lx", fb, currentAttr);
                }
            }
        }

        optAppliedTuning = true;
    }

    iter->release();
}

void nredOptProcessKext(void*, KernelPatcher&, size_t, mach_vm_address_t, size_t) {
    applyFramebuffer60HzHints();
}

bool NRedOptService::init(OSDictionary* dictionary) {
    if (!super::init(dictionary)) {
        return false;
    }

    optSmooth60Hz  = checkKernelArgument("-NRedOptSmooth");
    optVerboseLogs = checkKernelArgument("-NRedOptVerbose");

    SYSLOG("NRedOpt", "Loaded NootedRedOpt (smooth60Hz=%d, verbose=%d)", optSmooth60Hz ? 1 : 0, optVerboseLogs ? 1 : 0);
    return true;
}

void NRedOptService::free() {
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

    applyFramebuffer60HzHints();

    OSDictionary* fbMatch = IOService::serviceMatching("IOFramebuffer");
    if (fbMatch != nullptr) {
        IOService::addMatchingNotification(
            gIOMatchedNotification,
            fbMatch,
            [](void*, void*, IOService*, IONotifier*) -> bool {
                applyFramebuffer60HzHints();
                return true;
            },
            nullptr
        );
        fbMatch->release();
    }

    registerService();
    return true;
}

void NRedOptService::stop(IOService* provider) {
    super::stop(provider);
}
