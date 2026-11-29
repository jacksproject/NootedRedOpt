set_project("NootedRedOpt")
set_version("1.0.0", {build = "1"})

add_rules("mode.debug", "mode.release")

local sdk_dir = os.getenv("MACKERNELSDK_DIR") or path.join(os.scriptdir(), "MacKernelSDK")
local lilu_dir = os.getenv("LILU_DIR") or path.join(os.scriptdir(), "Lilu")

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

    -- Resolve NootedRedOpt_Entry.cpp whether placed at NootedRedOpt/NootedRedOpt_Entry.cpp
    -- or NootedRedOpt_ReadyFiles/NootedRedOpt_Entry.cpp
    local entry_src = "NootedRedOpt/NootedRedOpt_Entry.cpp"
    if not os.isfile(path.join(os.scriptdir(), entry_src)) then
        local alt_entry = "NootedRedOpt_ReadyFiles/NootedRedOpt_Entry.cpp"
        if os.isfile(path.join(os.scriptdir(), alt_entry)) then
            entry_src = alt_entry
        end
    end

    add_files(
        "NootedRedOpt/NootedRedOpt.cpp",
        entry_src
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
        "-mmacosx-version-min=26.5"
    }
    if sysroot and sysroot ~= "" then
        table.insert(cx_flags, "-isysroot")
        table.insert(cx_flags, sysroot)
    end
    add_cxflags(table.unpack(cx_flags), {force = true})

    on_link(function (target)
        os.mkdir(path.directory(target:targetfile()))
        local args = {
            "-arch", "x86_64",
            "-kext",
            "-undefined", "dynamic_lookup",
            "-lkmod",
            "-lkmodc++",
            "-macos_version_min", "26.5"
        }
        if sysroot and sysroot ~= "" then
            table.insert(args, "-syslibroot")
            table.insert(args, sysroot)
            local kext_lib_dir = path.join(sysroot, "System", "Library", "Extensions", "System.kext", "PlugIns")
            if os.isdir(kext_lib_dir) then
                table.insert(args, "-L" .. kext_lib_dir)
            end
        end
        for _, obj in ipairs(target:objectfiles()) do
            table.insert(args, obj)
        end
        table.insert(args, "-o")
        table.insert(args, target:targetfile())
        os.vrunv("ld", args)
    end)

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
