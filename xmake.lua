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

    add_includedirs(
        "NootedRedOpt",
        "MacKernelSDK/Headers/Kernel",
        "MacKernelSDK/Headers/IOKit",
        "MacKernelSDK/MacKernelSDK/Headers/Kernel",
        "MacKernelSDK/MacKernelSDK/Headers/IOKit",
        "Lilu/MacKernelSDK/Headers/Kernel",
        "Lilu/MacKernelSDK/Headers/IOKit",
        "Lilu/Lilu/Headers",
        "Lilu/Headers",
        "Lilu",
        "Lilu/Lilu"
    )

    on_config(function (target)
        for _, p in ipairs({
            "Lilu/Headers/kern_api.hpp",
            "Lilu/Lilu/Headers/kern_api.hpp",
            "../Lilu/Headers/kern_api.hpp",
            "../Lilu/Lilu/Headers/kern_api.hpp"
        }) do
            if os.isfile(p) then
                target:add("includedirs", path.directory(path.directory(p)))
            end
        end

        local sdk_candidates = {
            "/Applications/Xcode_26.6.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX26.5.sdk",
            "/Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX26.5.sdk",
            "/Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk"
        }
        try {
            function ()
                local out = os.iorun("xcrun --sdk macosx --show-sdk-path")
                if out and #out:trim() > 0 then
                    table.insert(sdk_candidates, 1, out:trim())
                end
            end
        }

        for _, sdkroot in ipairs(sdk_candidates) do
            if os.isdir(sdkroot) then
                local kfw = path.join(sdkroot, "System/Library/Frameworks/Kernel.framework/Headers")
                local iofw = path.join(sdkroot, "System/Library/Frameworks/IOKit.framework/Headers")
                if os.isdir(kfw) then
                    target:add("sysincludedirs", kfw)
                end
                if os.isdir(iofw) then
                    target:add("sysincludedirs", iofw)
                end
                target:add("cxflags", "-F" .. path.join(sdkroot, "System/Library/Frameworks"), { force = true })
                break
            end
        end

        local kdks = os.dirs("/Library/Developer/KDKs/*.kdk")
        if kdks and #kdks > 0 then
            table.sort(kdks)
            local latest_kdk = kdks[#kdks]
            local kdk_kfw = path.join(latest_kdk, "System/Library/Frameworks/Kernel.framework/Headers")
            local kdk_iofw = path.join(latest_kdk, "System/Library/Frameworks/IOKit.framework/Headers")
            if os.isdir(kdk_kfw) then
                target:add("sysincludedirs", kdk_kfw)
            end
            if os.isdir(kdk_iofw) then
                target:add("sysincludedirs", kdk_iofw)
            end
        end

        if os.isfile("NootedRedOpt/NootedRedOpt_KernelCompat.h") then
            target:add("cxflags", "-include", "NootedRedOpt/NootedRedOpt_KernelCompat.h", { force = true })
        elseif os.isfile("NootedRedOpt_Fixed/NootedRedOpt_KernelCompat.h") then
            target:add("cxflags", "-include", "NootedRedOpt_Fixed/NootedRedOpt_KernelCompat.h", { force = true })
        end
    end)

    add_cxflags(
        "-mkernel",
        "-fno-builtin",
        "-fno-exceptions",
        "-fno-rtti",
        "-Wno-deprecated-declarations",
        "-fvisibility=hidden",
        "-fvisibility-inlines-hidden",
        "-D__PCIDRIVERKIT_IOPCIDEVICE_H__",
        "-D__MACKERNELSDK__=1",
        "-DMACKERNELSDK_VERSION=1",
        "-DKERNEL",
        "-DKERNEL_PRIVATE",
        "-DDRIVER_PRIVATE",
        "-DAPPLE",
        "-DNeXT",
        "-DPRODUCT_NAME=NootedRedOpt",
        "-DMODULE_VERSION=1.0.0",
        "-DLILU_KEXT_VERSION=1.7.3",
        "-D__PRIVATE_EXTERN__=__attribute__((visibility(\"hidden\")))",
        "-DDEBUG=1",
        { modes = { "debug" }, force = true }
    )
    add_cxflags(
        "-mkernel",
        "-fno-builtin",
        "-fno-exceptions",
        "-fno-rtti",
        "-Wno-deprecated-declarations",
        "-fvisibility=hidden",
        "-fvisibility-inlines-hidden",
        "-D__PCIDRIVERKIT_IOPCIDEVICE_H__",
        "-D__MACKERNELSDK__=1",
        "-DMACKERNELSDK_VERSION=1",
        "-DKERNEL",
        "-DKERNEL_PRIVATE",
        "-DDRIVER_PRIVATE",
        "-DAPPLE",
        "-DNeXT",
        "-DPRODUCT_NAME=NootedRedOpt",
        "-DMODULE_VERSION=1.0.0",
        "-DLILU_KEXT_VERSION=1.7.3",
        "-D__PRIVATE_EXTERN__=__attribute__((visibility(\"hidden\")))",
        "-DNDEBUG=1",
        { modes = { "release" }, force = true }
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
