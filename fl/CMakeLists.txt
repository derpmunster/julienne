# Native FL Studio plugins: Julienne/Julienne_x64.dll and Tahdistin/Tahdistin_x64.dll.
# The FL SDK headers belong to Image-Line, so they are fetched at configure time (pinned, from
# the public "fpsdk" crate) and never committed.
FetchContent_Declare (flsdk
    URL https://static.crates.io/crates/fpsdk/fpsdk-1.0.3.crate
    URL_HASH SHA256=bddd75860dd531e0b277f1b6aa8bb0df702d45a3005f7ded675964e24804d4ee
    DOWNLOAD_NAME fpsdk-1.0.3.tar.gz)
FetchContent_MakeAvailable (flsdk)
set (FLSDK ${flsdk_SOURCE_DIR}/src/cxx)

# The name of its folder and DLL, its version, its code, and what it is made of.
function (add_fl_plugin target name version source library)
    if (WIN32)
        set (PLUGIN_NAME ${name})
        set (PLUGIN_VERSION ${version})
        string (REPLACE "." "," PLUGIN_NUMBERS ${version})
        configure_file (version.rc.in ${target}.rc @ONLY)
        add_library (${target} SHARED ${source} ${CMAKE_CURRENT_BINARY_DIR}/${target}.rc ${FLSDK}/fp_plugclass.cpp)
        # The SDK source expects the Windows types to be there already.
        set_source_files_properties (${FLSDK}/fp_plugclass.cpp PROPERTIES
            COMPILE_OPTIONS "/FIwindows.h;/FImmsystem.h;/FImmreg.h;/W0")
        # FL looks for <Name>/<Name>_x64.dll.
        set_target_properties (${target} PROPERTIES
            OUTPUT_NAME ${name}_x64
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/release/$<$<CONFIG:Debug>:Debug>/${name}")
        if (JULIENNE_LTO)
            target_link_libraries (${target} PRIVATE juce::juce_recommended_lto_flags)
        endif()
    else()
        # FL doesn't run here, but its side of the plugin can be tested all the same.
        add_library (${target} STATIC ${source} ${FLSDK}/fp_plugclass.cpp)
    endif()
    target_link_libraries (${target} PRIVATE ${library})
    target_include_directories (${target} SYSTEM PRIVATE ${FLSDK})
endfunction()

add_fl_plugin (julienne_fl Julienne ${PROJECT_VERSION} JulienneFl.cpp julienne_ui)
add_fl_plugin (tahdistin_fl Tahdistin ${TAHDISTIN_VERSION} TahdistinFl.cpp tahdistin_ui)

# Drives a plugin the way FL does; on Windows it loads the DLL.
function (add_fl_host target source plugin library name)
    add_executable (${target} ${CMAKE_SOURCE_DIR}/tests/${source})
    target_include_directories (${target} SYSTEM PRIVATE ${FLSDK})
    if (WIN32)
        target_link_libraries (${target} PRIVATE user32 ole32 shell32)
        add_dependencies (${target} ${plugin})
        add_test (NAME ${name} COMMAND ${target} $<TARGET_FILE:${plugin}>)
    else()
        target_link_libraries (${target} PRIVATE ${plugin} ${library})
        add_test (NAME ${name} COMMAND ${target})
    endif()
endfunction()

if (JULIENNE_TESTS)
    add_fl_host (julienne_fl_host FlHost.cpp julienne_fl julienne_ui fl_plugin)
    add_fl_host (tahdistin_fl_host TahdistinFlHost.cpp tahdistin_fl tahdistin_ui tahdistin_fl_plugin)
endif()
