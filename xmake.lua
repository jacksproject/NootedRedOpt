-- xmake.lua for NootedRedOpt.kext (Lilu plugin for AMD Ryzen 7 7730U on macOS Tahoe / Darwin 25)
-- Copyright (c) 2026 Shahin Sharkar

set_project("NootedRedOpt")
set_version("1.0.0")
set_xmakever("2.8.0")

add_rules("mode.debug", "mode.release")

target("NootedRedOpt")
    set_kind("binary")
    set_arch("x86_64")
    set_plat("macosx")

    add_rules("xcode.application")
    set_extension(".kext")

    -- Include Lilu headers and Kernel/IOKit headers only (do NOT add MacKernelSDK/Headers root,
    -- which exposes PCIDriverKit/IOPCIDevice.h and fails under -mkernel on macOS 26.5 SDK).
    add_includedirs(
        "NootedRedOpt",
        "Lilu/Lilu/Headers",
        "Lilu/Headers",
        "Lilu",
        "Lilu/Lilu",
        "MacKernelSDK/Headers/Kernel",
        "MacKernelSDK/Headers/IOKit"
    )

    -- Prevent PCIDriverKit/IOPCIDevice.h from being parsed if an SDK/SDK-overlay path reaches it
    add_defines(
        "__PCIDRIVERKIT_IOPCIDEVICE_H__",
        "PRODUCT_NAME=NootedRedOpt",
        "MODULE_VERSION=1.0.0",
        "LILU_KEXT_VERSION=1.7.3"
    )

    on_config(function (target)
        local candidates = {
            "Lilu/Headers/kern_api.hpp",
            "Lilu/Lilu/Headers/kern_api.hpp",
            "../Lilu/Headers/kern_api.hpp"
        }
        for _, p in ipairs(candidates) do
            if os.isfile(p) then
                target:add("includedirs", path.directory(path.directory(p)))
            end
        end
    end)

    add_cxflags(
        "-mkernel",
        "-fno-builtin",
        "-fno-exceptions",
        "-fno-rtti",
        "-fvisibility=hidden",
        "-fvisibility-inlines-hidden",
        "-D__PRIVATE_EXTERN__=__attribute__((visibility(\"hidden\")))",
        "-DDEBUG=1",
        { modes = { "debug" } }
    )
    add_cxflags(
        "-mkernel",
        "-fno-builtin",
        "-fno-exceptions",
        "-fno-rtti",
        "-fvisibility=hidden",
        "-fvisibility-inlines-hidden",
        "-D__PRIVATE_EXTERN__=__attribute__((visibility(\"hidden\")))",
        "-DNDEBUG=1",
        { modes = { "release" } }
    )

    add_ldflags(
        "-mkernel",
        "-nostdlib",
        "-Wl,-kext",
        "-lkmod",
        "-lkmodc++",
        "-lcc_kext",
        "-lz",
        { force = true }
    )

    local sources = {
        "NootedRedOpt/NootedRedOpt.cpp",
        "NootedRedOpt/NootedRedOpt_Entry.cpp"
    }
    for _, s in ipairs({
        "Lilu/Lilu/Sources/kern_iokit.cpp",
        "Lilu/Sources/kern_iokit.cpp"
    }) do
        if os.isfile(s) then
            table.insert(sources, s)
        end
    end
    add_files(table.unpack(sources))

    after_build(function (target)
        local bundle = target:targetfile()
        print("Built NootedRedOpt kext at: " .. bundle)
    end)
target_end()
