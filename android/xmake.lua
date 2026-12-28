add_rules("mode.debug", "mode.release")
set_policy("package.requires_lock", true)

if is_plat("android") then
    -- Same preloader package definition as Neat-android, so the cached build is reused.
    package("preloader")
        set_homepage("https://github.com/LiteLDev/preloader-android")
        set_description("Preloader Android")
        add_urls("https://github.com/LiteLDev/preloader-android.git")
        add_versions("main", "main")
        add_deps("cmake")
        on_install("android", function (package)
            import("package.tools.cmake").install(package)
        end)
    package_end()

    add_requires("preloader", "fmt", "nlohmann_json")
    target("JavaUI")
        set_kind("shared")
        set_languages("c++20")
        set_runtimes("c++_shared")
        add_files("src/*.cpp", "../src/core/*.cpp", "../src/ui/*.cpp")
        -- The shared resource pack screen reads PPO profiles; Android itself has no PPO.
        add_files("../vendor/ppo/src/core/Config.cpp", "../vendor/ppo/src/core/UiPanel.cpp")
        add_includedirs("src", "../src", "../vendor/ppo/src")
        add_packages("preloader", "fmt", "nlohmann_json")
        add_links("log", "dl")
        -- std::stop_token in core/WorldScanner is still behind this switch in NDK r28's libc++.
        add_cxxflags("-Wall", "-Wextra", "-fexceptions", "-fexperimental-library")
        add_shflags("-Wl,-z,max-page-size=16384", "-Wl,--no-undefined")
        add_shflags("-Wl,-z,nodelete", {force = true})
        after_build(function(target)
            os.vrunv("python", {"scripts/package.py", target:targetfile(), get_config("ndk")})
        end)
else
    add_requires("nlohmann_json")
    target("AndroidLogicTests")
        set_kind("binary")
        set_default(true)
        set_languages("c++20")
        add_undefines("NDEBUG")
        add_packages("nlohmann_json")
        add_includedirs("src", "../src", "../vendor/ppo/src")
        add_files("tests/AndroidLogicTests.cpp", "../src/core/*.cpp", "../src/ui/*.cpp")
        add_files("../vendor/ppo/src/core/Config.cpp", "../vendor/ppo/src/core/UiPanel.cpp")
        add_tests("default")
        if is_plat("windows") then
            add_cxflags("/W4", "/utf-8")
            add_defines("NOMINMAX", "UNICODE", "_CRT_SECURE_NO_WARNINGS")
            add_syslinks("ws2_32")
        end
end
