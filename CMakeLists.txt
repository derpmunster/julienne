cmake_minimum_required (VERSION 3.25)
project (Julienne VERSION 0.0.10 LANGUAGES C CXX)

set (TAHDISTIN_VERSION 0.6.1)

set (CMAKE_CXX_STANDARD 20)
set (CMAKE_CXX_STANDARD_REQUIRED ON)
set (CMAKE_CXX_EXTENSIONS OFF)
set (CMAKE_POSITION_INDEPENDENT_CODE ON)

if (NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set (CMAKE_BUILD_TYPE Release)
endif()

option (JULIENNE_PLUGIN "Build the plugin; without it only the engine, which needs nothing but a compiler" ON)
option (JULIENNE_TESTS "Build the tests" ON)
option (JULIENNE_LTO "Link-time optimisation (turn off for quick test builds)" ON)

# Nothing to install before the plugin: the runtime is built in, as in ÄfÄX.
set (CMAKE_POLICY_DEFAULT_CMP0091 NEW)
set (CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# ------------------------------------------------------------------ the engine: plain C++, no JUCE
add_library (julienne_engine STATIC
    engine/BedPlayer.cpp
    engine/HitDetector.cpp
    engine/Instrument.cpp
    engine/Layers.cpp
    engine/Loop.cpp
    engine/NoisePlayer.cpp
    engine/RoomTail.cpp
    engine/WashPlayer.cpp
    engine/ShortSounds.cpp
    engine/SliceVoice.cpp
    engine/TempoGuess.cpp
    engine/TonalPlayer.cpp)
target_include_directories (julienne_engine PUBLIC engine)

if (MSVC)
    target_compile_options (julienne_engine PRIVATE /W4 /fp:fast)
else()
    # Lets the compiler add up sums four at a time. Unlike -ffast-math it leaves NaN alone,
    # so a host that sends one can still be caught.
    target_compile_options (julienne_engine PRIVATE -O3 -fno-math-errno -fno-trapping-math -fno-signed-zeros -fassociative-math -Wall -Wextra)
endif()

# ------------------------------------------------------------------ recorded guitars: strums, beats and correcting them, for Tahdistin
add_library (julienne_guitar STATIC
    guitar/Beats.cpp
    guitar/Bridge.cpp
    guitar/Corrected.cpp
    guitar/Correction.cpp
    guitar/Short.cpp
    guitar/Strums.cpp
    guitar/Takes.cpp)
target_link_libraries (julienne_guitar PUBLIC julienne_engine)
if (MSVC)
    target_compile_options (julienne_guitar PRIVATE /W4)
else()
    target_compile_options (julienne_guitar PRIVATE -Wall -Wextra)
endif()

# ------------------------------------------------------------------ Tahdistin, the editor for whole takes: cutting, cleaning, playing along
find_package (Threads REQUIRED)
add_library (tahdistin_engine STATIC
    tahdistin/Clean.cpp
    tahdistin/Cuts.cpp
    tahdistin/Ends.cpp
    tahdistin/Player.cpp
    tahdistin/Workshop.cpp)
target_link_libraries (tahdistin_engine PUBLIC julienne_guitar Threads::Threads)
if (MSVC)
    target_compile_options (tahdistin_engine PRIVATE /W4)
else()
    target_compile_options (tahdistin_engine PRIVATE -Wall -Wextra)
endif()

# ------------------------------------------------------------------ tests
if (JULIENNE_TESTS)
    enable_testing()
    add_executable (julienne_tests tests/EngineTests.cpp)
    target_link_libraries (julienne_tests PRIVATE julienne_engine)
    foreach (group hits recorded time smooth clicks short held tails decay bed wash slices files budget)
        add_test (NAME ${group} COMMAND julienne_tests ${group})
    endforeach()
    set_tests_properties (budget PROPERTIES RUN_SERIAL ON)      # it measures CPU time

    add_executable (julienne_instrument_tests tests/InstrumentTests.cpp)
    target_link_libraries (julienne_instrument_tests PRIVATE julienne_engine Threads::Threads)
    foreach (group tempo slices notes "carry on" shapes voices change threads budget)
        add_test (NAME instrument_${group} COMMAND julienne_instrument_tests ${group})
    endforeach()
    set_tests_properties (instrument_budget PROPERTIES RUN_SERIAL ON)

    # Without arguments it checks how it measures. With a folder of recordings it measures: see guitar/README.md.
    add_executable (julienne_guitar_tests tests/guitar/GuitarTests.cpp)
    target_link_libraries (julienne_guitar_tests PRIVATE julienne_guitar Threads::Threads)
    add_test (NAME guitar COMMAND julienne_guitar_tests)
    add_test (NAME guitar_takes COMMAND julienne_guitar_tests takes)

    # Without arguments it checks what cleaning promises. With "in.wav out.wav" it cleans a file to listen to.
    add_executable (tahdistin_clean_tests tests/tahdistin/CleanTests.cpp)
    target_link_libraries (tahdistin_clean_tests PRIVATE tahdistin_engine)
    add_test (NAME tahdistin_clean COMMAND tahdistin_clean_tests)

    add_executable (tahdistin_tests tests/tahdistin/EngineTests.cpp)
    target_link_libraries (tahdistin_tests PRIVATE tahdistin_engine)
    foreach (group cuts ends player recording workshop)
        add_test (NAME tahdistin_${group} COMMAND tahdistin_tests ${group})
    endforeach()
endif()

# ------------------------------------------------------------------ command line tools for listening tests
add_executable (julienne_stretch tools/Stretch.cpp)
target_link_libraries (julienne_stretch PRIVATE julienne_engine)
add_executable (julienne_quantize tools/Quantize.cpp)
target_link_libraries (julienne_quantize PRIVATE julienne_guitar)

# ------------------------------------------------------------------ loading, saving and the window: JUCE
if (JULIENNE_PLUGIN)
    include (FetchContent)
    FetchContent_Declare (JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.15
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable (JUCE)

    # IBM Plex Sans Condensed, SIL Open Font License, built into the plugin.
    juce_add_binary_data (julienne_fonts HEADER_NAME "FontData.h" NAMESPACE fontdata SOURCES
        assets/fonts/IBMPlexSansCondensed-Regular.ttf
        assets/fonts/IBMPlexSansCondensed-SemiBold.ttf)
    set_target_properties (julienne_fonts PROPERTIES POSITION_INDEPENDENT_CODE ON)

    add_library (julienne_ui STATIC
        app/LoopFile.cpp
        app/Pcm.cpp
        app/Session.cpp
        ui/Look.cpp
        ui/OpenDialog.cpp
        ui/Slices.cpp
        ui/Window.cpp)
    target_include_directories (julienne_ui PUBLIC app ui)
    target_link_libraries (julienne_ui
        PRIVATE
            julienne_fonts
            juce::juce_audio_formats
            juce::juce_data_structures
            juce::juce_gui_basics
        PUBLIC
            julienne_engine
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)
    target_compile_definitions (julienne_ui PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_USE_MP3AUDIOFORMAT=1
        JUCE_MODAL_LOOPS_PERMITTED=1      # only the tests and the screenshot tool run one
        JULIENNE_VERSION="${PROJECT_VERSION}")
    # What links to this uses JUCE's headers without compiling its modules once more.
    target_include_directories (julienne_ui INTERFACE $<TARGET_PROPERTY:julienne_ui,INCLUDE_DIRECTORIES>)
    target_compile_definitions (julienne_ui INTERFACE $<TARGET_PROPERTY:julienne_ui,COMPILE_DEFINITIONS>)

    # Tahdistin's take and window. It uses Julienne's reading of files and its open dialog.
    add_library (tahdistin_ui STATIC
        tahdistin/Case.cpp
        tahdistin/PhoneFile.cpp
        tahdistin/Purposes.cpp
        tahdistin/Session.cpp
        tahdistin/Trace.cpp
        tahdistin/Window.cpp
        tahdistin/WindowPaint.cpp)
    # National Park, SIL Open Font License: its letters come from an engraving machine, as on a pacemaker.
    juce_add_binary_data (tahdistin_fonts HEADER_NAME "TahdistinFontData.h" NAMESPACE tahdistinfontdata SOURCES
        assets/fonts/NationalPark-Medium.ttf
        assets/fonts/NationalPark-Bold.ttf)
    set_target_properties (tahdistin_fonts PROPERTIES POSITION_INDEPENDENT_CODE ON)
    target_link_libraries (tahdistin_ui PRIVATE tahdistin_fonts PUBLIC tahdistin_engine julienne_ui)
    if (WIN32)
        target_link_libraries (tahdistin_ui PRIVATE mfuuid)     # only names; PhoneFile.cpp loads the DLLs when it needs them
    endif()
    target_compile_definitions (tahdistin_ui PUBLIC TAHDISTIN_VERSION="${TAHDISTIN_VERSION}")

    add_subdirectory (fl)
    add_subdirectory (standalone)

    # Draws the window into a PNG, to look at it without a host.
    add_executable (julienne_screenshot tools/Screenshot.cpp)
    target_link_libraries (julienne_screenshot PRIVATE julienne_ui)

    add_executable (tahdistin_screenshot tools/TahdistinScreenshot.cpp)
    target_link_libraries (tahdistin_screenshot PRIVATE tahdistin_ui)

    if (JULIENNE_TESTS)
        add_executable (julienne_session_tests tests/SessionTests.cpp)
        target_link_libraries (julienne_session_tests PRIVATE julienne_ui)
        add_test (NAME session COMMAND julienne_session_tests)

        add_executable (tahdistin_session_tests tests/tahdistin/SessionTests.cpp)
        target_link_libraries (tahdistin_session_tests PRIVATE tahdistin_ui)
        add_test (NAME tahdistin_session COMMAND tahdistin_session_tests)
        add_test (NAME tahdistin_session_takes COMMAND tahdistin_session_tests takes)

        add_executable (tahdistin_app_tests tests/tahdistin/AppTests.cpp)
        target_link_libraries (tahdistin_app_tests PRIVATE tahdistin_host)
        foreach (group take card)
            add_test (NAME tahdistin_app_${group} COMMAND tahdistin_app_tests ${group})
        endforeach()

        # Needs a screen, so Linux runs it by hand: xvfb-run build/julienne_window_tests
        add_executable (julienne_window_tests tests/WindowTests.cpp)
        target_link_libraries (julienne_window_tests PRIVATE julienne_ui)
        add_executable (tahdistin_window_tests tests/tahdistin/WindowTests.cpp)
        target_link_libraries (tahdistin_window_tests PRIVATE tahdistin_ui)
        if (WIN32)
            add_test (NAME window COMMAND julienne_window_tests)
            foreach (group IN ITEMS tasks takes plugin app)
                add_test (NAME tahdistin_window_${group} COMMAND tahdistin_window_tests ${group})
            endforeach()
            set_tests_properties (window tahdistin_window_tasks tahdistin_window_takes tahdistin_window_plugin tahdistin_window_app PROPERTIES RUN_SERIAL ON)     # there is only one mouse
        endif()
    endif()
endif()
