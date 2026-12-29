# Tahdistin as a program of its own, Tahdistin.exe: the plugin's take and window with a sound card instead of FL Studio.
add_library (tahdistin_host STATIC
    Host.cpp
    Keeper.cpp
    SoundCard.cpp
    WindowsSound.cpp
    ${JUCE_MODULES_DIR}/juce_audio_devices/juce_audio_devices.cpp)
target_link_libraries (tahdistin_host PUBLIC tahdistin_ui)
# Only Windows' own sound. ASIO would need an agreement with Steinberg.
target_compile_definitions (tahdistin_host PUBLIC JUCE_WASAPI=1 JUCE_DIRECTSOUND=0 JUCE_ASIO=0 JUCE_ALSA=0 JUCE_JACK=0)

if (JULIENNE_TESTS)
    # Needs a sound card, so it isn't among the tests either.
    add_executable (tahdistin_card_tests ${CMAKE_SOURCE_DIR}/tests/tahdistin/CardTests.cpp)
    target_link_libraries (tahdistin_card_tests PRIVATE tahdistin_host)
endif()

add_executable (tahdistin_app WIN32 TahdistinApp.cpp)
target_link_libraries (tahdistin_app PRIVATE tahdistin_host)
if (WIN32)
    string (REPLACE "." "," APP_NUMBERS ${TAHDISTIN_VERSION})
    configure_file (app.rc.in tahdistin_app.rc @ONLY)
    target_sources (tahdistin_app PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/tahdistin_app.rc)
    set_target_properties (tahdistin_app PROPERTIES
        OUTPUT_NAME Tahdistin
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/release/$<$<CONFIG:Debug>:Debug>/app")
    if (JULIENNE_LTO)
        target_link_libraries (tahdistin_app PRIVATE juce::juce_recommended_lto_flags)
    endif()

    if (JULIENNE_TESTS)
        # Uses the finished program. It isn't among the tests, because it writes where Tahdistin keeps its take: only the
        # build machine runs it.
        add_executable (tahdistin_app_host ${CMAKE_SOURCE_DIR}/tests/tahdistin/AppHost.cpp)
        target_link_libraries (tahdistin_app_host PRIVATE julienne_guitar user32 gdi32 shell32 ole32 winmm)
        add_dependencies (tahdistin_app_host tahdistin_app)
    endif()
endif()
