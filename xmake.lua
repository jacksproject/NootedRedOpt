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

    -- Include Lilu headers first so <Headers/kern_iokit.hpp> (WIOKit) and standard
    -- IOKit kernel headers are resolved before MacKernelSDK's PCIDriverKit headers.
    add_includedirs(
        "NootedRedOpt",
        "Lilu/Lilu/Headers",
        "Lilu/Headers",
        "Lilu",
        "Lilu/Lilu",
        "MacKernelSDK/Headers/Kernel",
        "MacKernelSDK/Headers/IOKit",
        "MacKernelSDK/Headers",
        "MacKernelSDK"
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

    add_defines(
        "PRODUCT_NAME=NootedRedOpt",
        "MODULE_VERSION=1.0.0",
        "LILU_KEXT_VERSION=1.7.3"
    )

    add_files(
        "NootedRedOpt/NootedRedOpt.cpp",
        "NootedRedOpt/NootedRedOpt_Entry.cpp"
    )

    after_build(function (target)
        local bundle = target:targetfile()
        print("Built NootedRedOpt kext at: " .. bundle)
    end)
target_end()
