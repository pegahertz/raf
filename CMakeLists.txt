cmake_minimum_required(VERSION 3.22)
project(Raf VERSION 2.7.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE 9.0.7: a local copy when JUCE_DIR_PATH points to one (-DJUCE_DIR_PATH=...), otherwise downloaded once into the build folder
set(JUCE_DIR_PATH "$ENV{USERPROFILE}/plugin-dev/juce-9.0.7/JUCE" CACHE PATH "Folder of a local JUCE 9.0.7; leave it missing to download JUCE")
if(NOT EXISTS "${JUCE_DIR_PATH}/CMakeLists.txt")
    if(POLICY CMP0135)
        cmake_policy(SET CMP0135 NEW)
    endif()
    include(FetchContent)
    # SOURCE_SUBDIR names a folder that does not exist: the archive is only unpacked here and added below, so nothing of JUCE is built unless Raf uses it
    FetchContent_Declare(juce URL https://github.com/juce-framework/JUCE/archive/refs/tags/9.0.7.tar.gz SOURCE_SUBDIR not-added-here)
    FetchContent_MakeAvailable(juce)
    set(RAF_JUCE_DIR "${juce_SOURCE_DIR}")
else()
    set(RAF_JUCE_DIR "${JUCE_DIR_PATH}")
endif()
message(STATUS "JUCE: ${RAF_JUCE_DIR}")
add_subdirectory("${RAF_JUCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE" EXCLUDE_FROM_ALL)

if(MSVC)
    add_compile_options(/utf-8)
    # Static runtime: the plugin needs no VC++ Redistributable on other computers
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

juce_add_plugin(Raf
    COMPANY_NAME "Raf Audio"
    BUNDLE_ID com.rafaudio.raf
    PLUGIN_MANUFACTURER_CODE Rafa
    PLUGIN_CODE Raf1
    FORMATS VST3
    PRODUCT_NAME "Raf"
    DESCRIPTION "Modular FX Rack for FL Studio"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES Fx
    COPY_PLUGIN_AFTER_BUILD FALSE
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)

juce_add_binary_data(RafData SOURCES Assets/JetBrainsMono-Medium.ttf Assets/SpaceGrotesk-Medium.ttf Assets/SpaceGrotesk-Bold.ttf Assets/raf_logo.png)

set(RAF_SOURCES
    Source/Effects.cpp
    Source/PitchShifter.cpp
    Source/FxFilter.cpp
    Source/FxDrive.cpp
    Source/FxDynamics.cpp
    Source/SmoothOtt.cpp
    Source/EqMath.cpp
    Source/LinearPhase.cpp
    Source/ProEq.cpp
    Source/BandFollower.cpp
    Source/OutputGuard.cpp
    Source/TimeShaper.cpp
    Source/FxSpace.cpp
    Source/Fx27Drive.cpp
    Source/Fx27Filter.cpp
    Source/Fx27Dynamics.cpp
    Source/Fx27Space.cpp
    Source/Fx27Motion.cpp
    Source/TimeTape.cpp
    Source/Spectral.cpp
    Source/ScaleLock.cpp
    Source/FxErosion.cpp
    Source/Granulator.cpp
    Source/ModuleViews.cpp
    Source/Modulators.cpp
    Source/PitchTracker.cpp
    Source/Mseg.cpp
    Source/Envelope.cpp
    Source/EnvelopeView.cpp
    Source/HostedModule.cpp
    Source/TrustedPath.cpp
    Source/Theme.cpp
    Source/Rack.cpp
    Source/FactoryPatches.cpp
    Source/PatchLibrary.cpp
    Source/PatchBrowser.cpp
    Source/PluginProcessor.cpp
    Source/UiCommon.cpp
    Source/ValueText.cpp
    Source/ValueBox.cpp
    Source/LfoView.cpp
    Source/MsegEditor.cpp
    Source/ProEqView.cpp
    Source/TimeShaperView.cpp
    Source/GranulatorView.cpp
    Source/SpectralView.cpp
    Source/LiveViews.cpp
    Source/UiRack.cpp
    Source/PluginEditor.cpp)

# Release: /O2 + /fp:fast for Raf's own code (JUCE is compiled with the standard floating point rules)
if(MSVC)
    set_source_files_properties(${RAF_SOURCES} PROPERTIES COMPILE_OPTIONS "$<$<CONFIG:Release>:/O2;/fp:fast>")
endif()

target_sources(Raf PRIVATE ${RAF_SOURCES})
target_include_directories(Raf PUBLIC Source ThirdParty)

target_compile_definitions(Raf PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_PLUGINHOST_VST3=1
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_MODAL_LOOPS_PERMITTED=0)

target_link_libraries(Raf
    PRIVATE
        RafData
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# Tests: the same sources as a console application
juce_add_console_app(RafTests PRODUCT_NAME "RafTests")
target_sources(RafTests PRIVATE ${RAF_SOURCES} Tests/TestMain.cpp Tests/AutomationTests.cpp Tests/V2Tests.cpp Tests/Phase2Tests.cpp Tests/Phase2Ui.cpp Tests/Phase3Tests.cpp Tests/Phase3Ui.cpp Tests/ValueEntryTests.cpp Tests/Round1Mods.cpp Tests/Round1Dsp.cpp Tests/Round1Ui.cpp Tests/Round2Keys.cpp Tests/Round2Dsp.cpp Tests/Round2Ui.cpp Tests/Round2Safety.cpp Tests/ReleaseTests.cpp Tests/Round3Tests.cpp Tests/Round3Ui.cpp Tests/Round3Cost.cpp Tests/Round4Tests.cpp Tests/Round5Tests.cpp Tests/ClipFile.cpp Tests/SiteCards.cpp)
target_include_directories(RafTests PRIVATE Source ThirdParty)
target_compile_definitions(RafTests PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=0)
if(MSVC)
    target_link_options(RafTests PRIVATE /MAP)      # turns the addresses of a crash report into names
endif()
target_link_libraries(RafTests PRIVATE RafData
    juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
