cmake_minimum_required(VERSION 3.25)
project(video_editor_desktop CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(reflectcpp CONFIG REQUIRED)

# The project document and its JSON. Plain C++: no Qt, no Apple headers.
add_library(document STATIC
  src/document/document_json.cpp
  src/document/invariants.cpp
  src/document/notation.cpp
  src/document/text.cpp
  src/document/timeline.cpp)
target_include_directories(document PUBLIC src)
target_link_libraries(document PUBLIC reflectcpp::reflectcpp)
target_compile_options(document PRIVATE -Wall -Wextra)

# Every edit as a pure function over the document. Plain C++ as well.
add_library(operations STATIC
  src/operations/add_clip.cpp
  src/operations/add_text.cpp
  src/operations/common.cpp
  src/operations/delete_clip.cpp
  src/operations/delete_text.cpp
  src/operations/move_clip.cpp
  src/operations/params.cpp
  src/operations/placement.cpp
  src/operations/read_tools.cpp
  src/operations/registry.cpp
  src/operations/remove_ranges.cpp
  src/operations/split_clip.cpp
  src/operations/text_common.cpp
  src/operations/tracks.cpp
  src/operations/trim_clip.cpp
  src/operations/update_text.cpp)
target_link_libraries(operations PUBLIC document)
target_compile_options(operations PRIVATE -Wall -Wextra)

# What is in the footage, on the timeline.
add_library(footage STATIC src/footage/footage.cpp)
target_link_libraries(footage PUBLIC document)
target_compile_options(footage PRIVATE -Wall -Wextra)

# The agent. Its system prompt is the web app's file, built in (plans/12 D10(d)).
set(SYSTEM_PROMPT_FILE backend/app/agent/prompts/system_v2.md)
set(system_prompt_path ${CMAKE_CURRENT_SOURCE_DIR}/../${SYSTEM_PROMPT_FILE})
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${system_prompt_path})
file(READ ${system_prompt_path} SYSTEM_PROMPT_TEXT)
configure_file(src/agent/system_prompt_text.hpp.in
  ${CMAKE_CURRENT_BINARY_DIR}/generated/agent/system_prompt_text.hpp @ONLY)

add_library(agent STATIC
  src/agent/agent_loop.cpp
  src/agent/chat_client.cpp
  src/agent/footage_log.cpp
  src/agent/json_text.cpp
  src/agent/llm.cpp
  src/agent/perception.cpp
  src/agent/revise_prompt.cpp
  src/agent/system_prompt.cpp
  src/agent/tools.cpp)
target_include_directories(agent PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
# The libcurl that is part of macOS; find_package could pick up one from MacPorts or Homebrew.
target_link_libraries(agent PUBLIC footage operations PRIVATE curl)
target_compile_options(agent PRIVATE -Wall -Wextra)

# Media files through FFmpeg's libraries (LGPL parts only, plans/12 D2).
find_package(FFMPEG REQUIRED)
add_library(media STATIC src/media/frames.cpp src/media/libav.cpp src/media/media_file.cpp)
target_include_directories(media SYSTEM PUBLIC ${FFMPEG_INCLUDE_DIRS})
target_link_directories(media PUBLIC ${FFMPEG_LIBRARY_DIRS})
target_link_libraries(media PUBLIC footage ${FFMPEG_LIBRARIES})
target_compile_options(media PRIVATE -Wall -Wextra)

# The analyzers that build an asset's footage index.
find_package(whisper CONFIG REQUIRED)
add_library(analysis STATIC
  src/analysis/analyze.cpp
  src/analysis/captions.cpp
  src/analysis/shots.cpp
  src/analysis/silences.cpp
  src/analysis/transcript.cpp)
target_link_libraries(analysis PUBLIC agent media whisper)
target_compile_options(analysis PRIVATE -Wall -Wextra)

add_executable(editor-cli src/cli/main.cpp)
target_link_libraries(editor-cli PRIVATE analysis)
target_compile_options(editor-cli PRIVATE -Wall -Wextra)

# Which picture and sound belong to a time, decoding, and sound output. No Qt.
add_library(playback STATIC
  src/engine/colour.cpp
  src/engine/frame_times.cpp
  src/engine/picture_store.cpp
  src/engine/player.cpp
  src/engine/sound_output.cpp
  src/engine/video_decoder.cpp
  src/engine/video_source.cpp)
target_link_libraries(playback PUBLIC media
  "-framework AudioToolbox" "-framework CoreAudio" "-framework CoreVideo")
target_compile_options(playback PRIVATE -Wall -Wextra)

# The app's window. Off by default, so the rest builds without Qt (plan 13 §4.1).
option(EDITOR_APP "Build the app; needs Qt 6.10" OFF)
if(EDITOR_APP)
  enable_language(OBJCXX)
  set(QT_NO_PRIVATE_MODULE_WARNING ON)  # RHI counts as private; the Qt version is pinned (D-009)
  find_package(Qt6 6.10 REQUIRED COMPONENTS Gui GuiPrivate Quick QuickControls2 ShaderTools)
  qt_standard_project_setup(REQUIRES 6.10)
  set_source_files_properties(src/app/Main.qml PROPERTIES QT_RESOURCE_ALIAS Main.qml)
  qt_add_executable(editor MACOSX_BUNDLE src/app/main.cpp src/app/measure.cpp)
  qt_add_qml_module(editor URI Editor
    QML_FILES src/app/Main.qml
    SOURCES
      src/app/player_controller.cpp src/app/player_controller.hpp
      src/engine/video_item.hpp src/engine/video_item.mm)
  set_source_files_properties(src/engine/video_item.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
  qt_add_shaders(editor shaders PREFIX /engine/shaders BASE src/engine/shaders
    FILES src/engine/shaders/video.frag src/engine/shaders/video.vert)
  target_include_directories(editor PRIVATE src/app src/engine)
  target_link_libraries(editor PRIVATE playback Qt6::GuiPrivate Qt6::Quick Qt6::QuickControls2
    "-framework Metal")
  target_compile_options(editor PRIVATE -Wall -Wextra)
endif()

include(CTest)
if(BUILD_TESTING)
  find_package(GTest CONFIG REQUIRED)
  find_package(nlohmann_json CONFIG REQUIRED)
  find_package(nlohmann_json_schema_validator CONFIG REQUIRED)
  include(GoogleTest)

  function(add_suite name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE analysis playback GTest::gtest_main
      nlohmann_json::nlohmann_json nlohmann_json_schema_validator::validator)
    target_compile_options(${name} PRIVATE -Wall -Wextra)
    target_compile_definitions(${name} PRIVATE
      CASES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../cases/operations"
      FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
      SCHEMAS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/schemas")
    gtest_discover_tests(${name} DISCOVERY_TIMEOUT 60)
  endfunction()

  add_suite(document_tests tests/document_json_test.cpp)
  add_suite(operation_case_tests tests/operation_cases_test.cpp)
  add_suite(operation_tests tests/operations_test.cpp)
  add_suite(agent_tests tests/agent_test.cpp)
  add_suite(chat_client_tests tests/chat_client_test.cpp)
  add_suite(analysis_tests tests/analysis_test.cpp)
  add_suite(playback_tests tests/playback_test.cpp)
endif()
