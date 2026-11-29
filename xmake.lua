set_project("NootedRedOpt")
set_version("1.0.0", {build = "1"})

add_rules("mode.debug", "mode.release")

local sdk_dir = os.getenv("MACKERNELSDK_DIR") or path.join(os.scriptdir(), "MacKernelSDK")
local lilu_dir = os.getenv("LILU_DIR") or path.join(os.scriptdir(), "Lilu")

-- Search standard and nested Lilu layouts for Headers/kern_api.hpp
local lilu_inc_root = nil
local candidates = {
    lilu_dir,
    path.join(lilu_dir, "Lilu"),
    path.join(os.scriptdir(), "..", "Lilu"),
    path.join(os.scriptdir(), "..", "Lilu", "Lilu"),
    path.join(os.scriptdir(), "build", "Lilu"),
    path.join(os.scriptdir(), "build", "Lilu", "Lilu")
}

for _, cand in ipairs(candidates) do
    if os.isfile(path.join(cand, "Headers", "kern_api.hpp")) then
        lilu_inc_root = cand
        break
    end
end

if not lilu_inc_root then
    raise("Could not locate Lilu's Headers/kern_api.hpp. Clone https://github.com/acidanthera/Lilu.git into " .. lilu_dir .. " or set LILU_DIR=/path/to/Lilu before running xmake.")
end

local lilu_start_src = path.join(lilu_inc_root, "Sources", "kern_start.cpp")
if not os.isfile(lilu_start_src) then
    raise("Found Headers/kern_api.hpp at " .. lilu_inc_root .. ", but missing " .. lilu_start_src)
end

-- Resolve SDK path directly from SDKROOT or standard Xcode/CommandLineTools SDK paths
local sysroot = os.getenv("SDKROOT")
if not sysroot or sysroot == "" then
    local sdk_paths = {
        "/Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk",
        "/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk"
    }
    for _, sp in ipairs(sdk_paths) do
        if os.isdir(sp) then
            sysroot = sp
            break
        end
    end
end

-- Locate libz from sysroot or Homebrew so ld never fails with "library 'z' not found"
local z_lib_dir = nil
if sysroot and sysroot ~= "" then
    local sys_z = path.join(sysroot, "usr", "lib", "libz.tbd")
    if os.isfile(sys_z) then
        z_lib_dir = path.join(sysroot, "usr", "lib")
    end
end
if not z_lib_dir then
    local brew_z_dirs = {
        "/usr/local/opt/zlib/lib",
        "/opt/homebrew/opt/zlib/lib"
    }
    for _, bz in ipairs(brew_z_dirs) do
        if os.isdir(bz) then
            z_lib_dir = bz
            break
        end
    end
end

target("NootedRedOpt")
    set_kind("binary")
    set_arch("x86_64")
    set_plat("macosx")
    set_extension("")
    set_filename("NootedRedOpt")

    add_includedirs(
        path.join(os.scriptdir(), "NootedRedOpt"),
        lilu_inc_root,
        path.join(lilu_inc_root, "Headers"),
        sdk_dir,
        path.join(sdk_dir, "Headers"),
        {public = true}
    )

    add_files(
        "NootedRedOpt/NootedRedOpt.cpp",
        lilu_start_src
    )

    add_defines(
        "PRODUCT_NAME=NootedRedOpt",
        "MODULE_VERSION=1.0.0",
        "DEBUG_SYSLOG=1",
        "KERNEL",
        "XNU_KERNEL_PRIVATE",
        "_KERNEL",
        "__MACOS_X__"
    )

    local cx_flags = {
        "-mkernel",
        "-fno-builtin",
        "-fno-exceptions",
        "-fno-rtti",
        "-fno-common",
        "-fvisibility=hidden",
        "-fvisibility-inlines-hidden",
        "-mmacosx-version-min=15.0"
    }
    if sysroot and sysroot ~= "" then
        table.insert(cx_flags, "-isysroot")
        table.insert(cx_flags, sysroot)
    end
    add_cxflags(table.unpack(cx_flags), {force = true})

    -- Kernel extensions do not link user-space -lz; pass -Wl,-search_paths_first and optional zlib path only if found
    local ld_flags = {
        "-Wl,-kext",
        "-Wl,-undefined,dynamic_lookup",
        "-nostdlib",
        "-lkmod",
        "-lkmodc++",
        "-lcc_kext",
        "-mmacosx-version-min=15.0"
    }
    if z_lib_dir and z_lib_dir ~= "" then
        table.insert(ld_flags, "-L" .. z_lib_dir)
    end
    if sysroot and sysroot ~= "" then
        table.insert(ld_flags, "-Wl,-syslibroot," .. sysroot)
    end
    add_ldflags(table.unpack(ld_flags), {force = true})

    after_build(function (target)
        local targetfile = target:targetfile()
        local out_dir_path = path.directory(targetfile)
        local kext_root = path.join(out_dir_path, "NootedRedOpt.kext")
        local contents_dir = path.join(kext_root, "Contents")
        local macos_dir = path.join(contents_dir, "MacOS")

        os.rm(kext_root)
        os.mkdir(macos_dir)
        os.cp(targetfile, path.join(macos_dir, "NootedRedOpt"))
        os.cp("NootedRedOpt/Info.plist", path.join(contents_dir, "Info.plist"))
    end)
