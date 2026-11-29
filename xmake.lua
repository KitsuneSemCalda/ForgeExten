add_rules("mode.debug", "mode.release")
set_languages("c++23")
set_warnings("all", "extra", "pedantic", "error")

add_requires("lua 5.4", {system = false})
add_requires("sol2 3.5.0", "doctest 2.5.3")
add_requires("spdlog 1.17.0", {configs = {header_only = false}})
add_requireconfs("sol2.lua", {override = true, version = "5.4", system = false})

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

target("ForgeExten")
    set_kind("binary")
    add_files("src/**.cpp")
    add_includedirs("include")
    add_packages("lua", "sol2", "spdlog")
    -- packages/ is looked up relative to the repository root
    set_rundir("$(projectdir)")

target("tests")
    set_kind("binary")
    set_default(false)
    add_files("tests/**.cpp", "src/**.cpp|main.cpp")
    add_includedirs("include")
    add_packages("lua", "sol2", "spdlog", "doctest")
    set_rundir("$(projectdir)")
    add_tests("default")
