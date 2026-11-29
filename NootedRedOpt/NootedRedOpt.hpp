// NootedRedOpt.hpp
// Standalone Lilu companion kext for NootedRed on macOS Tahoe (Darwin 25)
// Copyright (c) 2026 Shahin Sharkar

#pragma once

#include <Headers/kern_api.hpp>
#include <Headers/kern_iokit.hpp>
#include <Headers/kern_patcher.hpp>
#include <Headers/kern_util.hpp>
#include <Headers/plugin_start.hpp>
#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IOReturn.h>
#include <IOKit/graphics/IOFramebuffer.h>
#include <IOKit/graphics/IOGraphicsTypes.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <kern/clock.h>
#include <sys/sysctl.h>

class NRedOptService final : public IOService {
    OSDeclareDefaultStructors(NRedOptService)

public:
    bool init(OSDictionary* dictionary = nullptr) override;
    void free() override;
    IOService* probe(IOService* provider, SInt32* score) override;
    bool start(IOService* provider) override;
    void stop(IOService* provider) override;
    IOReturn setPowerState(unsigned long powerStateOrdinal, IOService* whatDevice) override;
    void updateStatusNode(
        bool igpuMatched,
        UInt32 deviceId,
        UInt16 subVendorId,
        UInt16 subSystemId,
        UInt64 apertureMB,
        IOItemCount connections,
        UInt64 accelNodes,
        UInt64 applyCount,
        UInt64 wakeCount
    );
};

void nredOptProcessKext(void* user, KernelPatcher& patcher, size_t id, mach_vm_address_t slide, size_t size);
