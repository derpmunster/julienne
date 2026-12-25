# Native FL Studio plugin: Julienne/Julienne_x64.dll.
# The FL SDK headers belong to Image-Line, so they are fetched at configure time (pinned, from
# the public "fpsdk" crate) and never committed.
FetchContent_Declare (flsdk
    URL https://static.crates.io/crates/fpsdk/fpsdk-1.0.3.crate
    URL_HASH SHA256=bddd75860dd531e0b277f1b6aa8bb0df702d45a3005f7ded675964e24804d4ee
    DOWNLOAD_NAME fpsdk-1.0.3.tar.gz)
FetchContent_MakeAvailable (flsdk)
set (FLSDK ${flsdk_SOURCE_DIR}/src/cxx)

if (WIN32)
    configure_file (version.rc.in version.rc @ONLY)
    add_library (julienne_fl SHARED JulienneFl.cpp ${CMAKE_CURRENT_BINARY_DIR}/version.rc ${FLSDK}/fp_plugclass.cpp)
    # The SDK source expects the Windows types to be there already.
    set_source_files_properties (${FLSDK}/fp_plugclass.cpp PROPERTIES
        COMPILE_OPTIONS "/FIwindows.h;/FImmsystem.h;/FImmreg.h;/W0")
    # FL looks for <Name>/<Name>_x64.dll.
    set_target_properties (julienne_fl PROPERTIES
        OUTPUT_NAME Julienne_x64
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/release/$<$<CONFIG:Debug>:Debug>/Julienne")
    if (JULIENNE_LTO)
        target_link_libraries (julienne_fl PRIVATE juce::juce_recommended_lto_flags)
    endif()
else()
    # FL doesn't run here, but its side of the plugin can be tested all the same.
    add_library (julienne_fl STATIC JulienneFl.cpp ${FLSDK}/fp_plugclass.cpp)
endif()
target_link_libraries (julienne_fl PRIVATE julienne_ui)
target_include_directories (julienne_fl SYSTEM PRIVATE ${FLSDK})

if (JULIENNE_TESTS)
    # Drives the plugin the way FL does; on Windows it loads the DLL.
    add_executable (julienne_fl_host ${CMAKE_SOURCE_DIR}/tests/FlHost.cpp)
    target_include_directories (julienne_fl_host SYSTEM PRIVATE ${FLSDK})
    if (WIN32)
        target_link_libraries (julienne_fl_host PRIVATE user32 ole32 shell32)
        add_dependencies (julienne_fl_host julienne_fl)
        add_test (NAME fl_plugin COMMAND julienne_fl_host $<TARGET_FILE:julienne_fl>)
    else()
        target_link_libraries (julienne_fl_host PRIVATE julienne_fl julienne_ui)
        add_test (NAME fl_plugin COMMAND julienne_fl_host)
    endif()
endif()
