add_rules("mode.debug", "mode.release")
set_languages("c++23")
set_warnings("all", "extra", "pedantic", "error")

add_requires("lua 5.4", {system = false})
add_requires("sol2 3.5.0", "doctest 2.5.3")
add_requires("spdlog 1.17.0", {configs = {header_only = false}})
add_requireconfs("sol2.lua", {override = true, version = "5.4", system = false})
add_requires("libsdl3 3.4.20", {system = false})
add_requires("vulkan-hpp v1.4.335", "vulkan-loader 1.4.335+0", {system = false})
add_requires("cgltf v1.15", "stb 2026.03.18", {system = false})

-- The network module (ADR 0033). `xmake f --net=n` builds without it, and
-- without ENet.
option("net")
    set_default(true)
    set_showmenu(true)
    set_description("Build the server and client of the network module")
option_end()
if has_config("net") then
    add_requires("enet 1.3.18", {system = false})
end

-- script errors are reported by the engine, not printed by sol2 as well
add_defines("SOL_PRINT_ERRORS=0")

option("sanitize")
    set_default(false)
    set_showmenu(true)
    set_description("Build with AddressSanitizer and UndefinedBehaviorSanitizer")
option_end()

if has_config("sanitize") then
    set_policy("build.sanitizer.address", true)
    set_policy("build.sanitizer.undefined", true)
    -- make UBSan findings fail the run instead of only printing them
    add_cxflags("-fno-sanitize-recover=all")
end

-- Embeds skills/<name>/SKILL.md as <name>.h. The stock utils.bin2c rule names
-- headers after the file, so the SKILL.md files would overwrite each other.
rule("embed_skills")
    set_extensions(".md")
    add_orders("embed_skills", "c++.build.modules.builder")
    on_load(function (target)
        local headerdir = path.join(target:autogendir(), "skills")
        os.mkdir(headerdir)
        target:add("includedirs", headerdir)
    end)
    on_preparecmd_file(function (target, batchcmds, sourcefile, opt)
        import("rules.utils.bin2c.utils", {alias = "bin2c", rootdir = os.programdir()})
        local name = path.filename(path.directory(sourcefile))
        local headerfile = path.join(target:autogendir(), "skills", name .. ".h")
        bin2c.generate_headerfile(target, batchcmds, sourcefile,
            {headerfile = headerfile, progress = opt.progress})
        batchcmds:add_depfiles(sourcefile)
        batchcmds:set_depmtime(os.mtime(headerfile))
        batchcmds:set_depcache(target:dependfile(headerfile))
    end)
rule_end()

-- What the programs share and what a server and a player of one do, with
-- nothing that draws (ADR 0048). A program takes from it only what it uses.
target("engine")
    set_kind("static")
    set_default(false)
    add_files("src/**.cpp|main.cpp|server/main.cpp|render/*.cpp|client/display.cpp|client/join.cpp|project/*.cpp")
    if not has_config("net") then
        -- what uses ENet; the rest of the protocol is still measured by bench
        remove_files("src/server/server.cpp", "src/server/link.cpp",
                     "src/server/serve.cpp", "src/client/client.cpp")
    end
    add_includedirs("include", {public = true})
    add_packages("lua", "sol2", "spdlog", {public = true})
    if has_config("net") then
        add_packages("enet", {public = true})
        add_defines("FORGEEXTEN_NET", {public = true})
    end
    -- only the programs are installed
    on_install(function () end)
target_end()

-- The window and what needs it: drawing, and the commands that open it.
local function add_window()
    add_files("src/render/*.cpp", "src/render/*.c", "src/client/display.cpp")
    if has_config("net") then
        add_files("src/client/join.cpp")
    end
    -- the font of the HUD and its license, as arrays (assets/fonts/PROVENANCE.md)
    add_files("assets/fonts/*.ttf", "assets/fonts/*.txt",
              {rules = "utils.bin2c", extensions = {".ttf", ".txt"}})
    add_packages("libsdl3", "vulkan-hpp", "vulkan-loader", "cgltf", "stb")
    add_rules("utils.glsl2spv", {bin2c = true, targetenv = "vulkan1.3"})
    add_files("src/render/shaders/*.vert", "src/render/shaders/*.frag")
end

target("ForgeExten")
    set_kind("binary")
    add_deps("engine")
    add_files("src/main.cpp", "src/project/*.cpp")
    add_files("skills/*/SKILL.md", {rules = "embed_skills"})
    add_window()
    -- paths given to `xmake run ForgeExten` are relative to the repository root
    set_rundir("$(projectdir)")
target_end()

-- The server alone: no SDL3, no Vulkan, no models or fonts (ADR 0048).
if has_config("net") then
    target("ForgeExten-server")
        set_kind("binary")
        add_deps("engine")
        add_files("src/server/main.cpp")
        set_rundir("$(projectdir)")
        add_tests("arena", {runargs = {"--ticks", "60", "--port", "47777",
                                       "tests/fixtures/arena/packages"}})
    target_end()
end

target("tests")
    set_kind("binary")
    set_default(false)
    add_deps("engine")
    add_files("tests/**.cpp", "src/project/*.cpp")
    add_files("skills/*/SKILL.md", {rules = "embed_skills"})
    add_window()
    add_packages("doctest")
    if not has_config("net") then
        remove_files("tests/net/*.cpp", "tests/server/*.cpp",
                     "tests/client/*.cpp")
    end
    set_rundir("$(projectdir)")
    add_tests("default")
target_end()

-- Timings of the hot paths, run by hand on a release build (ADR 0038).
target("bench")
    set_kind("binary")
    set_default(false)
    add_deps("engine")
    add_files("bench/*.cpp")
    set_rundir("$(projectdir)")
target_end()

-- Many players on one server, over loopback, run by hand (ADR 0042). It forks,
-- so Linux only.
if has_config("net") and is_plat("linux") then
    target("load")
        set_kind("binary")
        set_default(false)
        add_deps("engine")
        add_files("bench/load/*.cpp")
    target_end()
end
