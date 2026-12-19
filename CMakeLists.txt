cmake_minimum_required(VERSION 3.22)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
project(FACEB VERSION 1.0.0)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/utf-8 /bigobj)
endif()

option(FACEB_WEB "Samplette tab inside the plugin" ON)
option(FACEB_TESTS "Build the tests" OFF)
set(FACEB_JUCE "" CACHE PATH "Local JUCE checkout (optional)")
if(FACEB_JUCE)
    add_subdirectory(${FACEB_JUCE} JUCE EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.9 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

set(FACEB_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND FACEB_FORMATS AU)
endif()

set(WV2 FALSE)
if(WIN32 AND FACEB_WEB)
    set(WV2 TRUE)
endif()

juce_add_plugin(FaceB
    PRODUCT_NAME "FACE B"
    COMPANY_NAME "VELOURS"
    COMPANY_WEBSITE "https://www.instagram.com/velourslabel"
    BUNDLE_ID "com.velours.faceb"
    PLUGIN_MANUFACTURER_CODE Velr
    PLUGIN_CODE Facb
    FORMATS ${FACEB_FORMATS}
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES Instrument Sampler
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    NEEDS_WEBVIEW2 ${WV2}
    COPY_PLUGIN_AFTER_BUILD FALSE)

juce_add_binary_data(FaceBData SOURCES Resources/Shrikhand-Regular.ttf Resources/BarlowCondensed-SemiBold.ttf Resources/BarlowCondensed-Bold.ttf)

add_library(FaceBEngine STATIC Source/Engine/Net.cpp Source/Engine/Analysis.cpp)
set_target_properties(FaceBEngine PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden)
target_include_directories(FaceBEngine PUBLIC libs/linear/include libs/linear libs/signalsmith-stretch libs/minimp3 PRIVATE libs/eigen)
if(APPLE)
    target_link_libraries(FaceBEngine PUBLIC "-framework Accelerate")
elseif(UNIX)
    target_link_libraries(FaceBEngine PUBLIC pthread)
endif()
if(MSVC)
    target_compile_definitions(FaceBEngine PUBLIC _USE_MATH_DEFINES NOMINMAX)
else()
    target_compile_options(FaceBEngine PRIVATE -O3)
endif()

set(FACEB_SOURCES Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/Look.cpp Source/Digger.cpp)
target_sources(FaceB PRIVATE ${FACEB_SOURCES})
target_compile_definitions(FaceB PUBLIC
    JUCE_WEB_BROWSER=$<BOOL:${FACEB_WEB}>
    JUCE_USE_CURL=$<IF:$<PLATFORM_ID:Linux>,1,0>
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0)
if(WV2)
    target_compile_definitions(FaceB PUBLIC JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1)
endif()
target_link_libraries(FaceB
    PRIVATE FaceBData FaceBEngine juce::juce_audio_utils juce::juce_audio_processors juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)

if(UNIX AND NOT APPLE)
    find_package(CURL REQUIRED)
    target_link_libraries(FaceB PRIVATE CURL::libcurl)
endif()

# the models travel inside each bundle
foreach(fmt ${FACEB_FORMATS})
    set(t FaceB_${fmt})
    if(APPLE)
        add_custom_command(TARGET ${t} POST_BUILD COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_DIR:${t}>/Contents/Resources/" COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_SOURCE_DIR}/Resources/models.fbw ${CMAKE_SOURCE_DIR}/Resources/catalogue.json "$<TARGET_BUNDLE_DIR:${t}>/Contents/Resources/")
    elseif(fmt STREQUAL "VST3")
        add_custom_command(TARGET ${t} POST_BUILD COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${t}>/../Resources/" COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_SOURCE_DIR}/Resources/models.fbw ${CMAKE_SOURCE_DIR}/Resources/catalogue.json "$<TARGET_FILE_DIR:${t}>/../Resources/")
    else()
        add_custom_command(TARGET ${t} POST_BUILD COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${t}>/" COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_SOURCE_DIR}/Resources/models.fbw ${CMAKE_SOURCE_DIR}/Resources/catalogue.json "$<TARGET_FILE_DIR:${t}>/")
    endif()
endforeach()

if(FACEB_TESTS)
    juce_add_console_app(faceb_host_test PRODUCT_NAME "faceb_host_test")
    target_sources(faceb_host_test PRIVATE tests/host_test.cpp ${FACEB_SOURCES})
    target_compile_definitions(faceb_host_test PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=$<IF:$<PLATFORM_ID:Linux>,1,0> JUCE_USE_MP3AUDIOFORMAT=1 JucePlugin_Name="FACE B" JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(faceb_host_test PRIVATE FaceBData FaceBEngine juce::juce_audio_utils juce::juce_audio_processors juce::juce_dsp juce::juce_recommended_config_flags)
    if(UNIX AND NOT APPLE)
        target_link_libraries(faceb_host_test PRIVATE CURL::libcurl)
    endif()
    juce_add_console_app(faceb_decode PRODUCT_NAME "faceb_decode")
    target_sources(faceb_decode PRIVATE tests/decode_test.cpp Source/Digger.cpp)
    target_compile_definitions(faceb_decode PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=$<IF:$<PLATFORM_ID:Linux>,1,0> JUCE_USE_MP3AUDIOFORMAT=1)
    target_link_libraries(faceb_decode PRIVATE FaceBEngine juce::juce_audio_formats juce::juce_data_structures juce::juce_graphics juce::juce_recommended_config_flags)
    if(UNIX AND NOT APPLE)
        target_link_libraries(faceb_decode PRIVATE CURL::libcurl)
    endif()
    add_executable(faceb_purity tests/purity_test.cpp)
    target_link_libraries(faceb_purity PRIVATE FaceBEngine)
endif()
