set_project("d5-projective-dynamics")
set_languages("cxx20")
add_rules("mode.debug", "mode.release")

option("viewer")
    set_default(true)
    set_showmenu(true)
    set_description("Build the desktop graphics targets (GLFW and OpenGL 3.3)")
option_end()

-- A numerical-only configure would otherwise drop the GUI dependencies from the lock.
if has_config("viewer") then
    set_policy("package.requires_lock", true)
end

add_requires("eigen 5.0.1", {system = false})

target("pd_core")
    set_kind("static")
    add_includedirs("include", {public = true})
    add_packages("eigen", {public = true})
    add_files("src/core/*.cpp")
target_end()

target("pd_tests")
    set_kind("binary")
    add_deps("pd_core")
    add_files("tests/numerics.cpp", "tests/dynamics.cpp")
    add_tests("numerics")
target_end()

target("pd_scenarios")
    set_kind("static")
    add_deps("pd_core", {public = true})
    add_files("src/scenarios/*.cpp")
target_end()

target("pd_experiments")
    set_kind("binary")
    add_deps("pd_scenarios")
    add_files("src/experiments/compression.cpp")
target_end()

target("pd_material_tests")
    set_kind("binary")
    add_deps("pd_scenarios")
    add_files("tests/materials.cpp")
    add_tests("materials")
target_end()

target("pd_contact_tests")
    set_kind("binary")
    add_deps("pd_scenarios")
    add_files("tests/contact.cpp")
    add_tests("contact")
target_end()

target("pd_mesh_io_tests")
    set_kind("binary")
    add_deps("pd_core")
    add_files("tests/mesh_io.cpp")
    add_tests("mesh_io")
target_end()

target("pd_obj_tests")
    set_kind("binary")
    add_deps("pd_core")
    add_files("tests/obj_volume.cpp")
    add_tests("obj_volume")
target_end()

target("pd_impact")
    set_kind("binary")
    add_deps("pd_scenarios")
    add_files("src/experiments/impact.cpp")
target_end()

target("pd_model_tests")
    set_kind("binary")
    add_deps("pd_scenarios")
    add_files("tests/models.cpp")
    add_tests("models")
target_end()

target("pd_interaction_tests")
    set_kind("binary")
    add_deps("pd_scenarios")
    add_includedirs("src/viewer")
    add_files("tests/interaction.cpp")
    add_tests("interaction")
target_end()

if has_config("viewer") then
    add_requires("glfw 3.4", {system = false})
    add_requires("glad v0.1.36", {system = false, configs = {gl_version = "3.3"}})
    add_requires("imgui v1.89.9", {system = false, configs = {glfw = true, opengl3 = true}})

    target("pd_viewer")
        set_kind("binary")
        add_deps("pd_scenarios")
        -- Keep --smoke on the real application path, including in the packaged demo.
        add_includedirs("src/viewer")
        add_files("src/viewer/*.cpp", "tests/viewer_smoke.cpp")
        add_packages("imgui", "glfw", "glad")
        -- Allow the desktop demo to run without the MSYS2 runtime on PATH.
        if is_plat("mingw") then
            add_syslinks("comdlg32", "shell32")
            add_ldflags("-static", {force = true})
        end
    target_end()

    -- Keep the display-dependent check separate from the headless numerical tests.
    target("pd_gl_check")
        set_kind("binary")
        add_files("tests/graphics.cpp")
        add_packages("imgui", "glfw", "glad")
    target_end()
end
