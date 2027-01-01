cmake_minimum_required(VERSION 3.22)
# The release tag passes -DAPP_VERSION; local builds use 1.0.0.
if(NOT APP_VERSION)
    set(APP_VERSION 1.0.0)
endif()
project(DawRecorder VERSION ${APP_VERSION} LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
                     GIT_TAG 8.0.8 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(RecorderSend
    PRODUCT_NAME "Recorder Send"
    COMPANY_NAME "AdsMusic"
    PLUGIN_MANUFACTURER_CODE Dwrc
    PLUGIN_CODE Rsnd
    BUNDLE_ID com.dawrecorder.send
    FORMATS VST3 AU)
target_sources(RecorderSend PRIVATE src/Plugin.cpp)

juce_add_gui_app(Recorder PRODUCT_NAME "DAW Recorder" COMPANY_NAME "AdsMusic"
    CAMERA_PERMISSION_ENABLED TRUE CAMERA_PERMISSION_TEXT "Shows your webcam in recordings."
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png" BUNDLE_ID com.dawrecorder.app)
target_sources(Recorder PRIVATE src/App.cpp src/WindowList.cpp src/Input.cpp)
if(WIN32)
    target_link_libraries(Recorder PRIVATE dwmapi)
elseif(APPLE)
    target_link_libraries(Recorder PRIVATE "-framework CoreGraphics")
endif()

juce_add_binary_data(Assets SOURCES assets/icon.png)
target_link_libraries(Recorder PRIVATE Assets)

target_compile_definitions(Recorder PRIVATE
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:Recorder,JUCE_VERSION>")

target_link_libraries(Recorder PRIVATE juce::juce_video)
if(WIN32 OR APPLE)
    target_compile_definitions(Recorder PRIVATE JUCE_USE_CAMERA=1)
endif()

foreach(t RecorderSend Recorder)
    target_compile_definitions(${t} PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
endforeach()
target_link_libraries(RecorderSend PRIVATE juce::juce_audio_utils)
target_link_libraries(Recorder PRIVATE juce::juce_gui_basics juce::juce_audio_formats)
