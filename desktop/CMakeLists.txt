cmake_minimum_required(VERSION 3.25)
project(video_editor_desktop CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(reflectcpp CONFIG REQUIRED)

# The project document and its JSON. Plain C++: no Qt, no Apple headers.
add_library(document STATIC src/document/document_json.cpp)
target_include_directories(document PUBLIC src)
target_link_libraries(document PUBLIC reflectcpp::reflectcpp)
target_compile_options(document PRIVATE -Wall -Wextra)

include(CTest)
if(BUILD_TESTING)
  find_package(GTest CONFIG REQUIRED)
  find_package(nlohmann_json CONFIG REQUIRED)
  find_package(nlohmann_json_schema_validator CONFIG REQUIRED)
  include(GoogleTest)

  add_executable(document_tests tests/document_json_test.cpp)
  target_link_libraries(document_tests PRIVATE document GTest::gtest_main
    nlohmann_json::nlohmann_json nlohmann_json_schema_validator::validator)
  target_compile_options(document_tests PRIVATE -Wall -Wextra)
  target_compile_definitions(document_tests PRIVATE
    FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
    SCHEMAS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/schemas")
  gtest_discover_tests(document_tests)
endif()
