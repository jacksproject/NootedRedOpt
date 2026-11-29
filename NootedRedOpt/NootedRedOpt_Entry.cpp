// NootedRedOpt_Entry.cpp
// Standard XNU kmod_info / OSKextStart / OSKextStop entry points
// forwarding plugin registration to Lilu's plugin_start.hpp without
// duplicating ADDPR(config).

#include <Headers/plugin_start.hpp>
#include <libkern/OSKextLib.h>
#include <mach/mach_types.h>
#include <stdint.h>

extern "C" {
    kern_return_t NootedRedOpt_start(kmod_info_t* ki, void* d);
    kern_return_t NootedRedOpt_stop(kmod_info_t* ki, void* d);

    __attribute__((visibility("default")))
    kmod_info_t kmod_info = {
        0,
        KMOD_INFO_VERSION,
        static_cast<uint32_t>(-1),
        "com.shahinsharkar.NootedRedOpt",
        "1.0.0",
        static_cast<int32_t>(-1),
        0,
        0,
        0,
        0,
        NootedRedOpt_start,
        NootedRedOpt_stop
    };

    kern_return_t _start(kmod_info_t* ki, void* d) {
        return NootedRedOpt_start(ki, d);
    }

    kern_return_t _stop(kmod_info_t* ki, void* d) {
        return NootedRedOpt_stop(ki, d);
    }
}

kern_return_t NootedRedOpt_start(kmod_info_t* ki, void* d) {
    (void)ki;
    (void)d;
    if (ADDPR(config).pluginStart != nullptr) {
        ADDPR(config).pluginStart();
    }
    return KERN_SUCCESS;
}

kern_return_t NootedRedOpt_stop(kmod_info_t* ki, void* d) {
    (void)ki;
    (void)d;
    return KERN_SUCCESS;
}
