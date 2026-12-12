-- JavaUI (LeviLamina client native mod) + standalone unit tests.
--
-- Targets:
--  * javaui_core:  Pure C++20 logic & UI rendering models (no LeviLamina dependency).
--  * javaui_tests: Standalone unit test suite (`xmake run javaui_tests`).
--  * JavaUI:       LeviLamina client mod DLL + bundled JavaUI_Pack resource pack.
set_xmakever("3.0.0")
add_rules("mode.release", "mode.debug")

add_repositories("levimc-repo https://github.com/LiteLDev/xmake-repo.git")

option("with_mod")
    set_default(true)
    set_showmenu(true)
    set_description("Build the LeviLamina client mod DLL")
option_end()

if has_config("with_mod") then
    add_requires("levilamina 26.60.10", {configs = {target_type = "client"}})
    add_requires("levibuildscript")
end

-- Core + UI screens: ZERO LeviLamina dependency (fast compile + standalone unit tests).
target("javaui_core")
    set_kind("static")
    set_languages("c++20")
    add_files("src/core/*.cpp", "src/ui/*.cpp")
    add_includedirs("src", {public = true})
    if is_plat("windows") then
        set_runtimes("MD")
        add_syslinks("ws2_32")
        add_defines("NOMINMAX", "UNICODE", "_HAS_CXX23=1")
        add_cxflags("/utf-8")
    end

-- Standalone unit tests (`xmake run javaui_tests`).
target("javaui_tests")
    set_kind("binary")
    set_languages("c++20")
    add_undefines("NDEBUG")
    set_default(true)
    add_files("tests/test_javaui.cpp")
    add_deps("javaui_core")
    if is_plat("windows") then
        set_runtimes("MD")
        add_syslinks("ws2_32")
        add_defines("NOMINMAX", "UNICODE", "_HAS_CXX23=1")
        add_cxflags("/utf-8")
    end

-- LeviLamina client mod DLL.
if has_config("with_mod") then
target("JavaUI")
    set_kind("shared")
    set_languages("c++20")
    add_rules("@levibuildscript/linkrule")
    add_rules("@levibuildscript/modpacker", {
        modName = "JavaUI",
        modFile = "JavaUI.dll",
        modVersion = "1.0.0",
        modPlatform = "client"
    })
    add_files("src/core/*.cpp", "src/ui/*.cpp", "src/mod/*.cpp")
    add_includedirs("src")
    add_packages("levilamina")
    set_symbols("debug")
    if is_plat("windows") then
        set_toolchains("clang-cl")
        set_runtimes("MD")
        add_syslinks("user32", "shell32", "ws2_32")
        add_defines("NOMINMAX", "UNICODE", "_HAS_CXX23=1", "LL_PLAT_C")
        add_cxflags("/utf-8")
        add_shflags("/PDBALTPATH:%_PDB%", {force = true})
    end
    after_build(function (target)
        local src = path.join(os.projectdir(), "resource_packs", "JavaUI_Pack")
        local dst = path.join(os.projectdir(), "bin", "JavaUI", "resource_packs", "JavaUI_Pack")
        if os.isdir(src) then
            os.rm(dst)
            os.cp(src, dst)
            print("JavaUI: bundled UI pack -> " .. dst)
        else
            print("JavaUI: UI pack source missing, skipping bundle (" .. src .. ")")
        end
    end)
end
