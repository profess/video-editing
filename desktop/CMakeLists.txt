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

include(CTest)
if(BUILD_TESTING)
  find_package(GTest CONFIG REQUIRED)
  find_package(nlohmann_json CONFIG REQUIRED)
  find_package(nlohmann_json_schema_validator CONFIG REQUIRED)
  include(GoogleTest)

  function(add_suite name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE operations GTest::gtest_main
      nlohmann_json::nlohmann_json nlohmann_json_schema_validator::validator)
    target_compile_options(${name} PRIVATE -Wall -Wextra)
    target_compile_definitions(${name} PRIVATE
      CASES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../cases/operations"
      FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
      SCHEMAS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/schemas")
    gtest_discover_tests(${name})
  endfunction()

  add_suite(document_tests tests/document_json_test.cpp)
  add_suite(operation_case_tests tests/operation_cases_test.cpp)
  add_suite(operation_tests tests/operations_test.cpp)
endif()
