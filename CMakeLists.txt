cmake_minimum_required(VERSION 3.22)
project(StepSeq VERSION 1.0.0)
set(CMAKE_CXX_STANDARD 17)
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.8)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(StepSeq PRODUCT_NAME "StepSeq 303" COMPANY_NAME "StepSeq"
  PLUGIN_MANUFACTURER_CODE Stsq PLUGIN_CODE S303 FORMATS VST3
  IS_SYNTH TRUE NEEDS_MIDI_INPUT TRUE NEEDS_MIDI_OUTPUT TRUE VST3_CATEGORIES Instrument Synth)
juce_generate_juce_header(StepSeq)
target_sources(StepSeq PRIVATE Plugin.cpp)
target_compile_definitions(StepSeq PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(StepSeq PRIVATE juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
