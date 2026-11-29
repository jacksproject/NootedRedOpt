-- xmake.lua for NootedRedOpt.kext (Lilu plugin for AMD Ryzen 7 7730U on macOS Tahoe / Darwin 25)
-- Copyright (c) 2026 Shahin Sharkar

set_project("NootedRedOpt")
set_version("1.0.0")
set_xmakever("2.8.0")

add_rules("mode.debug", "mode.release")

option("mksdk")
    set_default("MacKernelSDK")
    set_showmenu(true)
    set_description("Path to acidanthera/MacKernelSDK directory")
option_end()

target("NootedRedOpt")
    set_kind("binary")
    set_arch("x86_64")
    set_plat("macosx")
    set_extension(".kext")
    add_options("mksdk")

    add_includedirs(
        "NootedRedOpt",
        "Lilu/Lilu/Headers",
        "Lilu/Headers",
        "Lilu",
        "Lilu/Lilu"
    )

    on_config(function (target)
        if target:data("nredopt_configured") then
            return
        end
        target:data_set("nredopt_configured", true)

        local ldflags = target:get("ldflags")
        if ldflags then
            local filtered = {}
            for _, flg in ipairs(ldflags) do
                if flg ~= "-lz" and flg ~= "-Wl,-lz" then
                    table.insert(filtered, flg)
                end
            end
            target:set("ldflags", filtered)
        end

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

        local opt_sdk = get_config("mksdk")
        local env_sdk = os.getenv("MACKERNELSDK_DIR")
        local sdk_roots = {}
        if env_sdk and #env_sdk > 0 then
            table.insert(sdk_roots, env_sdk)
        end
        if opt_sdk and #opt_sdk > 0 then
            table.insert(sdk_roots, opt_sdk)
        end
        for _, d in ipairs({
            "MacKernelSDK",
            "Vendor/MacKernelSDK",
            "Lilu/MacKernelSDK",
            "../MacKernelSDK"
        }) do
            table.insert(sdk_roots, d)
        end

        local chosen_sdk = nil
        for _, root in ipairs(sdk_roots) do
            if os.isdir(path.join(root, "Headers")) then
                chosen_sdk = root
                break
            elseif os.isdir(path.join(root, "MacKernelSDK/Headers")) then
                chosen_sdk = path.join(root, "MacKernelSDK")
                break
            end
        end

        if chosen_sdk then
            print("Using MacKernelSDK at: " .. chosen_sdk)
            local hdr_root = path.join(chosen_sdk, "Headers")
            target:add("sysincludedirs", hdr_root)
            if os.isdir(path.join(hdr_root, "Kernel")) then
                target:add("sysincludedirs", path.join(hdr_root, "Kernel"))
            end
            if os.isdir(path.join(hdr_root, "IOKit")) then
                target:add("sysincludedirs", path.join(hdr_root, "IOKit"))
            end
            local lib_x86 = path.join(chosen_sdk, "Library/x86_64")
            if os.isdir(lib_x86) then
                target:add("ldflags", "-L" .. lib_x86, { force = true })
            end
        end

        -- Provide SDK usr/lib fallback search path so ld can resolve system stubs if -lz is passed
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
            local usr_lib = path.join(sdkroot, "usr/lib")
            if os.isdir(usr_lib) then
                target:add("ldflags", "-L" .. usr_lib, { force = true })
                break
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
