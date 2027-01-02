cmake_minimum_required(VERSION 3.25)
project(video_editor_desktop VERSION 0.1.0 LANGUAGES CXX OBJCXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
add_compile_options(-Wall -Wextra)

find_package(reflectcpp CONFIG REQUIRED)

# The project document and its JSON. Plain C++: no Qt, no Apple headers.
add_library(document STATIC
  src/document/canvas.cpp
  src/document/document_json.cpp
  src/document/effects.cpp
  src/document/generic.cpp
  src/document/invariants.cpp
  src/document/made_needs.cpp
  src/document/masks.cpp
  src/document/notation.cpp
  src/document/processing.cpp
  src/document/properties.cpp
  src/document/text.cpp
  src/document/shapes.cpp
  src/document/sound_effects.cpp
  src/document/text_style.cpp
  src/document/shown_picture.cpp
  src/document/time_map.cpp
  src/document/timeline.cpp src/document/transitions.cpp
  src/document/transition_kinds.cpp
  src/document/animation.cpp)
target_include_directories(document PUBLIC src)
target_link_libraries(document PUBLIC reflectcpp::reflectcpp)

# Every edit as a pure function over the document. Plain C++ as well.
add_library(operations STATIC
  src/operations/edits/add_clip.cpp
  src/operations/edits/add_text.cpp
  src/operations/apply_group.cpp
  src/operations/support/common.cpp
  src/operations/compare.cpp
  src/operations/edits/delete_clip.cpp
  src/operations/edits/delete_text.cpp
  src/operations/describe.cpp
  src/operations/ids.cpp
  src/operations/edits/move_clip.cpp
  src/operations/support/params.cpp
  src/operations/support/placement.cpp
  src/operations/support/properties_view.cpp
  src/operations/edits/read_tools.cpp
  src/operations/registry.cpp
  src/operations/edits/place_clips.cpp
  src/operations/edits/remove_ranges.cpp
  src/operations/edits/set_clip_properties.cpp src/operations/edits/set_transition.cpp
  src/operations/edits/set_effects.cpp
  src/operations/edits/set_master_volume.cpp
  src/operations/edits/set_sound_effects.cpp
  src/operations/edits/set_processing.cpp
  src/operations/support/processing_common.cpp
  src/operations/support/steady.cpp
  src/operations/edits/set_keyframes.cpp
  src/operations/edits/set_mask.cpp
  src/operations/edits/split_clip.cpp
  src/operations/edits/roll_slip_slide.cpp
  src/operations/edits/copy_items.cpp
  src/operations/edits/replace_clip.cpp
  src/operations/edits/close_gaps.cpp
  src/operations/edits/join_clips.cpp
  src/operations/edits/copy_properties.cpp
  src/operations/support/cut_range.cpp
  src/operations/edits/add_captions.cpp
  src/operations/edits/set_text_style.cpp
  src/operations/edits/split_text.cpp
  src/operations/edits/join_texts.cpp
  src/operations/edits/replace_in_texts.cpp
  src/operations/edits/resize_project.cpp
  src/operations/support/text_common.cpp
  src/operations/support/effect_choice.cpp
  src/operations/support/person_mask.cpp
  src/operations/edits/shapes.cpp
  src/operations/edits/tracks.cpp
  src/operations/edits/retime_clip.cpp
  src/operations/edits/trim_clip.cpp
  src/operations/edits/update_text.cpp)
target_link_libraries(operations PUBLIC document)

# What belongs on the screen and in the sound at each frame.
add_library(playback STATIC
  src/playback/audio_plan.cpp src/playback/placement.cpp src/playback/scene.cpp src/playback/shake.cpp
  src/playback/shape_place.cpp src/playback/mask_place.cpp
  src/playback/text_layout.cpp src/playback/text_motion.cpp)
target_link_libraries(playback PUBLIC document)

# Snapping, and what a drag on the timeline means.
add_library(timeline STATIC src/timeline/drag.cpp src/timeline/quick_edits.cpp src/timeline/layout.cpp
  src/timeline/picture_place.cpp
  src/timeline/snapping.cpp)
target_link_libraries(timeline PUBLIC operations playback)

# What is in the footage, on the timeline.
add_library(footage STATIC
  src/footage/edit_issues.cpp
  src/footage/footage.cpp
  src/footage/highlights.cpp
  src/footage/layer_state.cpp
  src/footage/mix_loudness.cpp
  src/footage/music.cpp
  src/footage/retakes.cpp
  src/footage/search.cpp
  src/footage/tokens.cpp)
target_link_libraries(footage PUBLIC document)

# Talking to a language model.
add_library(model STATIC
  src/model/chat_client.cpp src/model/claude_client.cpp src/model/llm.cpp
  src/model/stream_parser.cpp src/model/streaming_client.cpp)
# The libcurl that is part of macOS; find_package could pick up one from MacPorts or Homebrew.
target_link_libraries(model PUBLIC document PRIVATE curl)

# The agent. Its system prompt is a file that is built in (plans/14 §4.7).
set(SYSTEM_PROMPT_FILE src/agent/prompts/system_v4.md)
set(system_prompt_path ${CMAKE_CURRENT_SOURCE_DIR}/${SYSTEM_PROMPT_FILE})
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${system_prompt_path})
file(READ ${system_prompt_path} SYSTEM_PROMPT_TEXT)
configure_file(src/agent/prompts/system_prompt_text.hpp.in
  ${CMAKE_CURRENT_BINARY_DIR}/generated/agent/prompts/system_prompt_text.hpp @ONLY)

add_library(agent STATIC
  src/agent/agent_loop.cpp
  src/agent/edit_review.cpp
  src/agent/progress.cpp
  src/agent/project_view.cpp
  src/agent/prompts/footage_log.cpp
  src/agent/prompts/outline.cpp
  src/agent/tools/bulk_cuts.cpp
  src/agent/tools/caption_tools.cpp
  src/agent/tools/planned_edits.cpp
  src/agent/tools/cut_ranges.cpp
  src/agent/tools/face_areas.cpp
  src/agent/tools/face_tools.cpp
  src/agent/tools/frame_tools.cpp
  src/agent/json_text.cpp
  src/agent/prompts/library_summary.cpp
  src/agent/tools/highlight_tools.cpp
  src/agent/tools/library_tools.cpp
  src/agent/tools/loudness_tools.cpp
  src/agent/tools/music_tools.cpp
  src/agent/tools/perception.cpp
  src/agent/tools/project_tools.cpp
  src/agent/prompts/revise_prompt.cpp
  src/agent/prompts/system_prompt.cpp
  src/agent/tool_runner.cpp
  src/agent/tools/tools.cpp
  src/agent/tools/transcript_tools.cpp)
target_include_directories(agent PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_link_libraries(agent PUBLIC footage model operations)

# Media files through FFmpeg's libraries (LGPL parts only, plans/12 D2).
find_package(FFMPEG REQUIRED)
add_library(media STATIC src/media/frames.cpp src/media/libav.cpp src/media/media_file.cpp
  src/media/pixel_buffer.cpp src/media/sound_reader.cpp src/media/still.mm)
set_source_files_properties(src/media/still.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
target_include_directories(media SYSTEM PUBLIC ${FFMPEG_INCLUDE_DIRS})
target_link_directories(media PUBLIC ${FFMPEG_LIBRARY_DIRS})
target_link_libraries(media PUBLIC footage ${FFMPEG_LIBRARIES}
  "-framework CoreGraphics" "-framework CoreVideo" "-framework ImageIO")

# The open project and its file: SQLite from macOS, as curl above.
add_library(project STATIC src/project/media_files.cpp src/project/project.cpp
  src/project/project_file.cpp src/project/sqlite.cpp)
target_link_libraries(project PUBLIC media operations PUBLIC sqlite3)

# The analyzers that build an asset's footage index.
find_package(whisper CONFIG REQUIRED)
add_library(analysis STATIC
  src/analysis/analyze.cpp
  src/analysis/beats.cpp
  src/analysis/captions.cpp
  src/analysis/faces.mm
  src/analysis/join_faces.cpp
  src/analysis/loudness.cpp
  src/analysis/motion.cpp
  src/analysis/shots.cpp
  src/analysis/silences.cpp
  src/analysis/sound_parts.cpp
  src/analysis/transcript.cpp)
set_source_files_properties(src/analysis/faces.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
target_link_libraries(analysis PUBLIC media model whisper "-framework Foundation" "-framework Vision")

# Files made from originals, such as a calm picture, with what macOS and FFmpeg offer. No Qt.
add_library(processing STATIC
  src/processing/camera_path.cpp
  src/processing/made_files.cpp
  src/processing/made_writer.cpp
  src/processing/needed_files.cpp
  src/processing/person.mm
  src/processing/picture_drawer.mm
  src/processing/picture_maker.cpp
  src/processing/picture_steps.cpp
  src/processing/smooth_motion.mm
  src/processing/stabilise.mm
  src/processing/voice.cpp)
set_source_files_properties(src/processing/picture_drawer.mm src/processing/person.mm
  src/processing/smooth_motion.mm src/processing/stabilise.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
target_link_libraries(processing PUBLIC media "-framework AudioToolbox" "-framework CoreImage"
  "-framework CoreMedia" "-framework Foundation" "-framework Metal" "-framework VideoToolbox"
  "-framework Vision")

add_executable(editor-cli src/cli/main.cpp)
target_link_libraries(editor-cli PRIVATE agent analysis processing)

# Decoding, the preview, and sound output. No Qt.
add_library(engine STATIC
  src/engine/drawing/colour.cpp
  src/engine/video/frame_times.cpp
  src/engine/sound/line_stretch.cpp
  src/engine/video/made_picture.cpp
  src/engine/sound/mixer.cpp
  src/engine/sound/sound_chain.cpp
  src/engine/sound/sound_filter.cpp
  src/engine/video/picture_store.cpp
  src/engine/playback_test/measure_backwards.cpp
  src/engine/playback_test/player.cpp
  src/engine/preview.cpp
  src/engine/sound/sound_output.cpp
  src/engine/video/source_pool.cpp
  src/engine/video/still_store.cpp
  src/engine/video/video_decoder.cpp
  src/engine/video/video_source.cpp)
# Its search for the best place is slow without, also in debug builds and tests.
set_source_files_properties(src/engine/sound/line_stretch.cpp PROPERTIES COMPILE_OPTIONS -O2)
target_link_libraries(engine PUBLIC media playback
  "-framework AudioToolbox" "-framework CoreAudio" "-framework CoreVideo")

# The app's window. Off by default, so the rest builds without Qt (plan 13 §4.1).
option(EDITOR_APP "Build the app; needs Qt 6.10" OFF)
# For us only: the app also reads the repo's .env, whose path is built in (never its contents).
option(EDITOR_DEV_ENV "Read the model settings from the repo's .env" OFF)
if(EDITOR_APP)
  set(QT_NO_PRIVATE_MODULE_WARNING ON)  # RHI counts as private; the Qt version is pinned (D-009)
  find_package(Qt6 6.10 REQUIRED COMPONENTS Gui GuiPrivate Network Quick QuickControls2 ShaderTools)
  qt_standard_project_setup(REQUIRES 6.10)

  # Drawing frames with the GPU, for the window and for export.
  qt_add_library(drawing STATIC src/engine/drawing/effect_chain.cpp src/engine/drawing/frame_drawer.mm
    src/engine/drawing/gpu_values.cpp src/engine/drawing/offscreen.mm
    src/engine/drawing/text_painter.cpp)
  set_source_files_properties(src/engine/drawing/frame_drawer.mm src/engine/drawing/offscreen.mm
    PROPERTIES COMPILE_OPTIONS -fobjc-arc)
  qt_add_shaders(drawing shaders NOGLSL NOHLSL PREFIX /engine/shaders BASE src/engine/drawing/shaders
    FILES src/engine/drawing/shaders/effect.frag src/engine/drawing/shaders/effect.vert
      src/engine/drawing/shaders/image.frag src/engine/drawing/shaders/image.vert
      src/engine/drawing/shaders/shape.frag src/engine/drawing/shaders/shape.vert
      src/engine/drawing/shaders/still.frag
      src/engine/drawing/shaders/transition.frag src/engine/drawing/shaders/transition.vert
      src/engine/drawing/shaders/video.frag src/engine/drawing/shaders/video.vert)
  # Bundled, so that texts look the same on every Mac.
  qt_add_resources(drawing fonts PREFIX /engine/fonts BASE src/engine/drawing/fonts
    FILES src/engine/drawing/fonts/DejaVuSans.ttf)
  target_link_libraries(drawing PUBLIC engine Qt6::Gui PRIVATE Qt6::GuiPrivate "-framework Metal")

  # The finished video as a file.
  qt_add_library(video_export STATIC src/export/caption_file.cpp src/export/encoded_file.cpp
    src/export/export_options.cpp src/export/export_video.cpp src/export/gif_writer.cpp
    src/export/movie_writer.cpp src/export/sound_writer.cpp)
  target_link_libraries(video_export PUBLIC drawing)

  # The window and what it binds to. A library, so that tests can use it without a window.
  file(GLOB_RECURSE editor_qml RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS src/app/qml/*.qml)
  foreach(file ${editor_qml})
    get_filename_component(name ${file} NAME)
    set_source_files_properties(${file} PROPERTIES QT_RESOURCE_ALIAS ${name})
  endforeach()
  set_source_files_properties(src/app/qml/controls/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
  file(GLOB editor_icons RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS src/app/icons/*.svg)
  foreach(file ${editor_icons})
    get_filename_component(name ${file} NAME)
    set_source_files_properties(${file} PROPERTIES QT_RESOURCE_ALIAS icons/${name})
  endforeach()
  qt_add_library(editor_ui STATIC)
  qt_add_qml_module(editor_ui URI Editor OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/Editor
    QML_FILES ${editor_qml}
    RESOURCES ${editor_icons}
    SOURCES
      src/app/conversation/agent_controller.cpp src/app/conversation/agent_controller.hpp
      src/app/app_controller.cpp src/app/app_controller.hpp
      src/app/conversation/conversation.cpp src/app/conversation/conversation.hpp
      src/app/editor/caption_import.cpp src/app/editor/caption_import.hpp
      src/app/editor/editor_session.cpp src/app/editor/editor_session.hpp
      src/app/settings/environment.cpp src/app/settings/environment.hpp
      src/app/background/export_controller.cpp src/app/background/export_controller.hpp
      src/app/background/export_settings.cpp src/app/background/export_settings.hpp
      src/app/background/indexer.cpp src/app/background/indexer.hpp
      src/app/background/made_storage.cpp src/app/background/made_storage.hpp
      src/app/background/maker.cpp src/app/background/maker.hpp
      src/app/settings/key_store.cpp src/app/settings/key_store.hpp
      src/app/editor/media_importer.cpp src/app/editor/media_importer.hpp
      src/app/editor/media_library.cpp src/app/editor/media_library.hpp
      src/app/settings/model_settings.cpp src/app/settings/model_settings.hpp
      src/app/editor/models.cpp src/app/editor/models.hpp
      src/app/editor/playback.cpp src/app/editor/playback.hpp
      src/app/playback_test/player_controller.cpp src/app/playback_test/player_controller.hpp
      src/app/background/speech_model.cpp src/app/background/speech_model.hpp
      src/app/editor/timeline_controller.cpp src/app/editor/timeline_controller.hpp
      src/app/editor/waveform_item.cpp src/app/editor/waveform_item.hpp
      src/engine/preview_item.cpp src/engine/preview_item.hpp
      src/engine/playback_test/video_item.cpp src/engine/playback_test/video_item.hpp)
  target_include_directories(editor_ui PUBLIC src/app src/app/background src/app/conversation
    src/app/editor src/app/playback_test src/app/settings src/engine
    src/engine/playback_test)  # Qt's generated code needs them
  target_link_libraries(editor_ui PUBLIC agent analysis processing video_export project timeline
    Qt6::GuiPrivate Qt6::Network Qt6::Quick Qt6::QuickControls2
    "-framework CoreFoundation" "-framework Security")
  if(EDITOR_DEV_ENV)
    set_source_files_properties(src/app/settings/environment.cpp PROPERTIES COMPILE_DEFINITIONS
      EDITOR_ENV_FILE="${CMAKE_CURRENT_SOURCE_DIR}/.env")
  endif()

  qt_add_executable(editor MACOSX_BUNDLE src/app/main.cpp src/app/playback_test/measure.cpp
                 src/app/playback_test/measure_project.cpp)
  target_link_libraries(editor PRIVATE editor_ui editor_uiplugin)
  # Placeholders until the app has a name (plan 13 §4.3). The Finder knows projects by the id.
  set(EDITOR_NAME "Video Editor")
  set(EDITOR_BUNDLE_ID "local.video-editor")
  target_sources(editor PRIVATE packaging/app.icns)
  set_source_files_properties(packaging/app.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  set_target_properties(editor PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/packaging/Info.plist.in)
endif()

include(CTest)
if(BUILD_TESTING)
  find_package(GTest CONFIG REQUIRED)
  find_package(nlohmann_json CONFIG REQUIRED)
  include(GoogleTest)

  # ctest starts a program for each test of a suite, so that slow ones run side by side. With
  # ONE_PROGRAM the whole suite is one test: for many short tests, whose start takes longest.
  # Nothing else runs beside the tests of ALONE: they want every picture in time.
  function(add_suite name source)
    cmake_parse_arguments(PARSE_ARGV 2 SUITE "ONE_PROGRAM" "ALONE" "")
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE agent analysis engine project timeline GTest::gtest_main
      nlohmann_json::nlohmann_json)
    target_compile_definitions(${name} PRIVATE
      CASES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/cases/operations"
      TIMELINE_CASES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/cases/timeline"
      PLAYBACK_CASES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/cases/playback"
      FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
      SCHEMAS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/schemas"
      SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/src")
    if(SUITE_ONE_PROGRAM)
      add_test(NAME ${name} COMMAND ${name})
    elseif(SUITE_ALONE)
      gtest_discover_tests(${name} DISCOVERY_TIMEOUT 60 TEST_FILTER "-${SUITE_ALONE}")
      gtest_discover_tests(${name} DISCOVERY_TIMEOUT 60 TEST_FILTER "${SUITE_ALONE}"
        TEST_LIST ${name}_alone PROPERTIES RUN_SERIAL TRUE)
    else()
      gtest_discover_tests(${name} DISCOVERY_TIMEOUT 60)
    endif()
  endfunction()

  add_suite(layers_tests tests/layers_test.cpp)
  add_suite(document_tests tests/document_json_test.cpp ONE_PROGRAM)
  add_suite(operation_case_tests tests/operation_cases_test.cpp ONE_PROGRAM)
  add_suite(operation_tests tests/operations_test.cpp ONE_PROGRAM)
  add_suite(retime_tests tests/retime_test.cpp ONE_PROGRAM)
  add_suite(footage_tests tests/footage_test.cpp ONE_PROGRAM)
  add_suite(agent_tests tests/agent_test.cpp ONE_PROGRAM)
  add_suite(face_tests tests/face_test.cpp ONE_PROGRAM)
  target_link_libraries(face_tests PRIVATE processing)
  add_suite(stream_parser_tests tests/stream_parser_test.cpp ONE_PROGRAM)
  add_suite(chat_client_tests tests/chat_client_test.cpp)
  add_suite(claude_client_tests tests/claude_client_test.cpp)
  add_suite(analysis_tests tests/analysis_test.cpp)
  add_suite(playback_tests tests/playback_test.cpp ONE_PROGRAM)
  add_suite(timeline_tests tests/timeline_test.cpp ONE_PROGRAM)
  add_suite(engine_tests tests/engine_test.cpp)
  add_suite(line_stretch_tests tests/line_stretch_test.cpp)
  add_suite(preview_tests tests/preview_test.cpp ALONE
    "Preview.PlaysWithTheSoundAsItsClock:PersonPreview.OpensTheNextOutlineBeforeItIsNeeded")
  add_suite(sound_tests tests/sound_test.cpp)
  target_link_libraries(preview_tests PRIVATE processing)
  add_suite(project_tests tests/project_test.cpp)
  add_suite(processing_tests tests/processing_test.cpp)
  target_link_libraries(processing_tests PRIVATE processing)
  if(EDITOR_APP)
    add_suite(drawing_tests tests/drawing_test.cpp)
    target_link_libraries(drawing_tests PRIVATE processing drawing)
    add_suite(export_tests tests/export_test.cpp)
    target_link_libraries(export_tests PRIVATE processing video_export)
    add_suite(export_format_tests tests/export_formats_test.cpp)
    target_link_libraries(export_format_tests PRIVATE video_export)
    add_suite(caption_file_tests tests/caption_file_test.cpp ONE_PROGRAM)
    target_link_libraries(caption_file_tests PRIVATE video_export)
    add_suite(app_export_tests tests/app_export_test.cpp)
    target_link_libraries(app_export_tests PRIVATE editor_ui)
    add_suite(app_tests tests/app_test.cpp)
    target_link_libraries(app_tests PRIVATE editor_ui)
    add_suite(app_made_tests tests/app_made_test.cpp)
    target_link_libraries(app_made_tests PRIVATE editor_ui)
    add_suite(app_agent_tests tests/app_agent_test.cpp)
    target_link_libraries(app_agent_tests PRIVATE editor_ui)
    find_package(Qt6 6.10 REQUIRED COMPONENTS Test)
    add_suite(window_tests tests/window_test.cpp)
    target_link_libraries(window_tests PRIVATE editor_ui editor_uiplugin Qt6::Test)
    qt_import_qml_plugins(window_tests)
    # By hand: it needs the network, a key and the speech model.
    add_executable(demo_run tests/demo_run.cpp)
    target_link_libraries(demo_run PRIVATE editor_ui editor_uiplugin Qt6::Test)
    qt_import_qml_plugins(demo_run)
  endif()
endif()
