// NootedRedOpt.hpp
// Complete header for NootedRedOpt companion kext targeting AMD Ryzen 7 7730U
// (0x15E7 / 0x1638, Renoir/Green Sardine) on macOS Tahoe (Darwin 25).
// Copyright (c) 2026 Shahin Sharkar

#ifndef NOOTEDREDOPT_HPP
#define NOOTEDREDOPT_HPP

#include <libkern/libkern.h>
#include <libkern/c++/OSObject.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSString.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSIterator.h>

#include <Headers/kern_api.hpp>
#include <Headers/kern_util.hpp>
#include <Headers/kern_iokit.hpp>
#include <Headers/plugin_start.hpp>

#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IORegistryEntry.h>
#include <IOKit/IOKitKeys.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/pwr_mgt/IOPMPowerState.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <IOKit/graphics/IOFramebuffer.h>

#include <kern/thread.h>
#include <mach/mach_time.h>
#include <sys/sysctl.h>

#ifndef PRODUCT_NAME
#define PRODUCT_NAME NootedRedOpt
#endif

#ifndef MODULE_VERSION
#define MODULE_VERSION 1.0.0
#endif

#ifndef xStringify
#define xStringify(x) #x
#endif

class NRedOptService : public IOService {
    OSDeclareDefaultStructors(NRedOptService)

public:
    virtual bool init(OSDictionary* dictionary = nullptr) override;
    virtual void free() override;
    virtual IOService* probe(IOService* provider, SInt32* score) override;
    virtual bool start(IOService* provider) override;
    virtual void stop(IOService* provider) override;
    virtual IOReturn setPowerState(unsigned long powerStateOrdinal, IOService* whatDevice) override;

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

#endif // NOOTEDREDOPT_HPP
