set_project("NootedRedOpt")
set_version("1.0.0", {build = "1"})

add_rules("mode.debug", "mode.release")

local sdk_dir = os.getenv("MACKERNELSDK_DIR") or path.join(os.scriptdir(), "MacKernelSDK")
local lilu_dir = os.getenv("LILU_DIR") or path.join(os.scriptdir(), "Lilu")

target("NootedRedOpt")
    set_kind("shared")
    set_arch("x86_64")
    set_plat("macosx")
    set_extension(".kext")
    set_filename("NootedRedOpt")

    add_includedirs(
        path.join(os.scriptdir(), "NootedRedOpt"),
        lilu_dir,
        path.join(lilu_dir, "Lilu", "Headers"),
        sdk_dir,
        path.join(sdk_dir, "Headers")
    )

    add_files(
        "NootedRedOpt/NootedRedOpt.cpp",
        path.join(lilu_dir, "Lilu", "Sources", "kern_start.cpp")
    )

    add_defines(
        "MODULE_VERSION=1.0.0",
        "DEBUG_SYSLOG=1",
        "KERNEL",
        "XNU_KERNEL_PRIVATE",
        "_KERNEL",
        "__MACOS_X__"
    )

    add_cxflags(
        "-mkernel",
        "-fno-builtin",
        "-fno-exceptions",
        "-fno-rtti",
        "-fno-common",
        "-fvisibility=hidden",
        "-fvisibility-inlines-hidden",
        "-mmacosx-version-min=15.0"
    )

    add_ldflags(
        "-kext",
        "-nostdlib",
        "-lkmod",
        "-lkmodc++",
        "-lcc_kext",
        "-mmacosx-version-min=15.0"
    )

    after_build(function (target)
        local targetfile = target:targetfile()
        local kext_root = path.join(path.directory(targetfile), "NootedRedOpt.kext")
        local contents_dir = path.join(kext_root, "Contents")
        local macos_dir = path.join(contents_dir, "MacOS")

        os.mkdir(macos_dir)
        os.cp(targetfile, path.join(macos_dir, "NootedRedOpt"))
        os.cp("NootedRedOpt/Info.plist", path.join(contents_dir, "Info.plist"))
    end)
