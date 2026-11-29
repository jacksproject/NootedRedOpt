-- xmake.lua for standalone NootedRedOpt.kext
add_rules("mode.debug", "mode.release")

local function find_lilu_root()
    local candidates = {
        "Lilu/Lilu",
        "Lilu",
        "../Lilu/Lilu",
        "../Lilu",
        "build/Lilu/Lilu",
        "build/Lilu",
    }
    for _, dir in ipairs(candidates) do
        if os.isfile(path.join(dir, "Headers", "kern_api.hpp")) then
            return dir
        end
    end
    for _, match in ipairs(os.files("**/Headers/kern_api.hpp")) do
        return path.directory(path.directory(match))
    end
    return nil
end

local function find_sdk_root(lroot)
    local candidates = {
        "MacKernelSDK",
        "Lilu/MacKernelSDK",
        "../MacKernelSDK",
        "../Lilu/MacKernelSDK",
        "build/MacKernelSDK",
    }
    if lroot ~= nil then
        table.insert(candidates, path.join(lroot, "MacKernelSDK"))
        table.insert(candidates, path.join(path.directory(lroot), "MacKernelSDK"))
    end
    for _, dir in ipairs(candidates) do
        if os.isdir(path.join(dir, "Headers")) then
            return dir
        end
    end
    return nil
end

local function find_sdk_headers(sdk_root)
    if sdk_root ~= nil then
        local inc = path.join(sdk_root, "Headers")
        if os.isdir(inc) then
            return inc
        end
    end
    for _, match in ipairs(os.files("**/IOKit/IOService.h")) do
        return path.directory(path.directory(match))
    end
    for _, match in ipairs(os.files("**/kern/assert.h")) do
        return path.directory(path.directory(match))
    end
    return nil
end

local function is_libz_item(val)
    local s = tostring(val or "")
    return s == "z" or s == "libz" or s == "-lz" or s == "-l:libz.tbd" or s == "-l:libz.dylib" or s:match("^%-l:libz%.") ~= nil
end

local function strip_libz_list(items)
    if type(items) ~= "table" then
        return items
    end
    local cleaned = {}
    for _, item in ipairs(items) do
        if not is_libz_item(item) then
            table.insert(cleaned, item)
        end
    end
    return cleaned
end

local function sanitize_target_libz(target, opt)
    target:set("links", strip_libz_list(target:get("links") or {}), {force = true})
    target:set("ldflags", strip_libz_list(target:get("ldflags") or {}), {force = true})
    target:set("shflags", strip_libz_list(target:get("shflags") or {}), {force = true})
    if opt and type(opt.linkflags) == "table" then
        opt.linkflags = strip_libz_list(opt.linkflags)
    end
end

target("NootedRedOpt")
    set_kind("binary")
    set_plat("macosx")
    set_arch("x86_64")
    set_toolchains("xcode")
    add_defines("MODULE_VERSION=1.0.0", "PRODUCT_NAME=NootedRedOpt")
    on_load(function (target)
        local lroot = find_lilu_root()
        local sdk_root = find_sdk_root(lroot)
        local sdk_inc = find_sdk_headers(sdk_root)

        target:add("includedirs", "NootedRedOpt")

        if lroot ~= nil then
            target:add("includedirs", lroot, path.join(lroot, "Headers"))
            local pstart = path.join(lroot, "Library", "plugin_start.cpp")
            if os.isfile(pstart) then
                target:add("files", pstart)
            end
        else
            raise("Could not locate Lilu headers (kern_api.hpp). Ensure Lilu is cloned or present in the workspace.")
        end

        if sdk_inc ~= nil then
            target:add("includedirs", sdk_inc)
        else
            raise("Could not locate MacKernelSDK/Headers. Ensure MacKernelSDK is cloned or present in the workspace.")
        end

        if sdk_root ~= nil then
            for _, libdir in ipairs({
                path.join(sdk_root, "Library"),
                path.join(sdk_root, "Libraries"),
                path.join(sdk_root, "libs"),
                path.join(sdk_root, "lib"),
            }) do
                if os.isdir(libdir) then
                    target:add("linkdirs", libdir)
                end
            end
        end

        sanitize_target_libz(target, nil)
    end)
    before_link(function (target, opt)
        sanitize_target_libz(target, opt)
    end)
    on_link(function (target, opt)
        sanitize_target_libz(target, opt)
        local linker, linkflags = target:tool("ld")
        linkflags = strip_libz_list(linkflags)
        local outfile = target:targetfile()
        os.mkdir(path.directory(outfile))
        os.vrunv(linker, table.join(linkflags, "-o", outfile, target:objectfiles()))
    end)
    add_files(
        "NootedRedOpt/NootedRedOpt.cpp",
        "NootedRedOpt/PluginStart.cpp"
    )
    add_cxflags(
        "-mkernel",
        "-fno-builtin",
        "-fno-rtti",
        "-fno-exceptions",
        "-fno-common",
        "-fvisibility=hidden",
        "-fvisibility-inlines-hidden",
        "-D__x86_64__",
        "-D__MACOS__",
        "-DKERNEL",
        "-DKERNEL_PRIVATE",
        "-DDRIVER_PRIVATE",
        "-DAPPLE",
        "-DNeXT",
        {force = true}
    )
    add_ldflags(
        "-mkernel",
        "-nostdlib",
        "-nodefaultlibs",
        "-Wl,-kext",
        "-Wl,-fatal_warnings",
        {force = true}
    )
    after_build(function (target)
        import("core.project.config")
        local mode = config.mode() or "release"
        local kext_dir = path.join(config.buildir(), "macosx", "x86_64", mode, "NootedRedOpt.kext")
        local contents_dir = path.join(kext_dir, "Contents")
        local macos_dir = path.join(contents_dir, "MacOS")
        os.mkdir(macos_dir)
        os.cp("NootedRedOpt/Info.plist", path.join(contents_dir, "Info.plist"))
        os.cp(target:targetfile(), path.join(macos_dir, "NootedRedOpt"))
    end)
```[span_1](start_span)[span_1](end_span)

http://googleusercontent.com/lmdx_content/dsOycijysBNqDlspUoecihVbpddDPdBBTFFJTmlTJjbiZQCxtXECwuftYRUMJsyXLnEIyrnuVjBvGgyLqjUNPZtTpMsLZdzXryMBcVKJEXRYlZVJioRAPKCJiMqJPJoIMfvibsBQsXbQewikqqfkTavkjDVPkwtDCrlPaRWLxxudJeIpkyLhnJdrNUjOmqoBBiUHEgoLZsepTFCMkTiHYuaqviMdscYZNDwKAhUeLQmgmEILpFEnaYiJBTHQKogwdFKqJYvWvYvXiMRWqNKdxxZzMYyJYZZAmOmeCKnRVSLuhSXInBUGeeWLoXDgXwnmchMbSSTMBQjczvflLBSkexXhQujtMQCVsvxUTxSwIdwFkjKiZeJERceOuWnfDSQbsdtwFkVUgCzaIPzzDESqUIHbYCOGUfDODQGWWHygzsBCPrBzEkTKGLYdmOFTlUCXdKik1096369
