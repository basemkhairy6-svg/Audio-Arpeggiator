cmake_minimum_required(VERSION 3.22)
project(AudioArpeggiator VERSION 1.0.0)
set(CMAKE_CXX_STANDARD 17)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(AudioArpeggiator
    PRODUCT_NAME "Audio Arpeggiator"
    COMPANY_NAME "Home"
    PLUGIN_MANUFACTURER_CODE Home
    PLUGIN_CODE Aarp
    FORMATS VST3)

target_sources(AudioArpeggiator PRIVATE Plugin.cpp)
target_compile_definitions(AudioArpeggiator PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(AudioArpeggiator PRIVATE
    juce::juce_audio_utils
    juce::juce_recommended_config_flags)
