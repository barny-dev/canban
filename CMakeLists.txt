cmake_minimum_required(VERSION 3.21)
project(canban VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
option(CANBAN_BUILD_TESTS "Build tests" ON)
option(CANBAN_USE_SYSTEM_DEPS "Use system dependencies" OFF)
option(CANBAN_WARNINGS_AS_ERRORS "Treat project warnings as errors" OFF)
option(CANBAN_SANITIZERS "Enable address and undefined behavior sanitizers" OFF)

include(cmake/ProjectOptions.cmake)
if(CANBAN_USE_SYSTEM_DEPS)
  find_path(YYJSON_INCLUDE_DIR yyjson.h REQUIRED)
  find_library(YYJSON_LIBRARY NAMES yyjson REQUIRED)
  add_library(yyjson UNKNOWN IMPORTED)
  set_target_properties(yyjson PROPERTIES IMPORTED_LOCATION "${YYJSON_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${YYJSON_INCLUDE_DIR}")
else()
  include(FetchContent)
  FetchContent_Declare(yyjson
    URL https://github.com/ibireme/yyjson/archive/refs/tags/0.10.0.tar.gz
    URL_HASH SHA256=0d901cb2c45c5586e3f3a4245e58c2252d6b24bf4b402723f6179523d389b165)
  FetchContent_MakeAvailable(yyjson)
endif()

add_library(cb_journal STATIC src/store/journal_codec.c)
target_include_directories(cb_journal PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
canban_project_options(cb_journal)

foreach(app IN ITEMS canban canband)
  add_executable(${app} apps/${app}.c)
  target_compile_definitions(${app} PRIVATE CANBAN_VERSION="${PROJECT_VERSION}-alpha.1")
  canban_project_options(${app})
endforeach()

if(CANBAN_BUILD_TESTS)
  enable_testing()
  add_executable(journal_tests tests/store/test_journal.c)
  target_link_libraries(journal_tests PRIVATE cb_journal)
  canban_project_options(journal_tests)
  add_test(NAME journal_framing COMMAND journal_tests)
  add_executable(canban_tests tests/unit/test_yyjson.c)
  target_link_libraries(canban_tests PRIVATE yyjson)
  canban_project_options(canban_tests)
  add_test(NAME yyjson_smoke COMMAND canban_tests)
  foreach(app IN ITEMS canban canband)
    add_test(NAME ${app}_entrypoint COMMAND ${CMAKE_COMMAND}
      -DAPP=$<TARGET_FILE:${app}> -DNAME=${app}
      -DVERSION=${PROJECT_VERSION}-alpha.1
      -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/entrypoint.cmake)
  endforeach()
endif()
