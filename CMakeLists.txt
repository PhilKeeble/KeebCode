cmake_minimum_required(VERSION 3.22)
project(KeebCode VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_package(Threads REQUIRED)
  find_package(CURL REQUIRED)
  set(HOST_CORE src/platform/linux/CellWidth.cpp src/platform/linux/LogFile.cpp src/platform/linux/ShellSupervisor.cpp
    src/platform/linux/CurlHttp.cpp src/platform/linux/Files.cpp src/platform/linux/Paths.cpp
    src/platform/linux/Process.cpp src/platform/linux/LineProcess.cpp)
  set(HOST_UI src/platform/linux/RemoteListener.cpp src/platform/linux/Console.cpp)
  set(HOST_LIBRARIES CURL::libcurl Threads::Threads)
elseif(WIN32)
  set(HOST_CORE src/platform/windows/Windows.cpp src/platform/windows/CellWidth.cpp
    src/platform/windows/LogFile.cpp
    src/platform/windows/WinHttp.cpp src/platform/windows/Files.cpp src/platform/windows/Paths.cpp
    src/platform/windows/Process.cpp src/platform/windows/LineProcess.cpp)
  set(HOST_UI src/platform/windows/RemoteListener.cpp src/platform/windows/Console.cpp)
  set(HOST_LIBRARIES winhttp ws2_32 user32)
else()
  message(FATAL_ERROR "KeebCode platform adapters are available for Linux and Windows only")
endif()
if(MSVC)
  add_compile_options(/W4 /permissive- /utf-8)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()
add_library(keeb_core STATIC
  ${HOST_CORE}
  src/history/Journal.cpp src/history/Project.cpp src/history/Replay.cpp
  src/data/Json.cpp src/data/Utf8.cpp src/config/Toml.cpp src/config/Settings.cpp
  src/core/Session.cpp src/core/Tokens.cpp src/core/Compaction.cpp src/core/LoopDetector.cpp src/core/Skills.cpp src/net/Sse.cpp
  src/providers/Chat.cpp
  src/mcp/Client.cpp
  src/tools/Registry.cpp src/tools/Files.cpp src/tools/Browse.cpp src/tools/Diff.cpp src/tools/SkillRead.cpp
  src/tools/Shell.cpp src/tools/Tools.cpp src/tools/Search.cpp src/tools/SearchHtml.cpp src/tools/Web.cpp
  src/tools/Html.cpp src/tools/PageText.cpp)
target_include_directories(keeb_core PUBLIC src)
target_compile_definitions(keeb_core PUBLIC KEEBCODE_VERSION="${PROJECT_VERSION}-dev")
target_link_libraries(keeb_core PUBLIC ${HOST_LIBRARIES})

add_library(keeb_ui STATIC src/ui/Editor.cpp src/ui/Mouse.cpp src/ui/Selection.cpp
  src/ui/Layout.cpp src/ui/WindowsInput.cpp src/ui/Transcript.cpp src/ui/DiffView.cpp src/ui/Screen.cpp)
target_link_libraries(keeb_ui PUBLIC keeb_core)

# The remote frontend ships in the same executable, without a web server package or CDN.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS src/remote/index.html src/remote/client.js)
file(READ src/remote/index.html REMOTE_HTML)
file(READ src/remote/client.js REMOTE_SCRIPT)
configure_file(src/remote/Page.hpp.in remote/Page.hpp @ONLY)

add_executable(keebcode src/main.cpp src/app/Controller.cpp src/app/Compaction.cpp src/app/Execution.cpp src/app/Loop.cpp
  src/app/Generation.cpp src/app/Probe.cpp src/app/Status.cpp src/app/History.cpp src/app/Jobs.cpp src/app/Skills.cpp src/app/Mcp.cpp
  ${HOST_UI} src/remote/Protocol.cpp src/remote/Remote.cpp src/remote/Snapshot.cpp
  src/ui/Terminal.cpp src/ui/View.cpp src/ui/Suggestions.cpp)
set_target_properties(keebcode PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/bin")
target_include_directories(keebcode PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(keebcode PRIVATE keeb_ui)

include(CTest)
if(BUILD_TESTING)
  add_executable(keeb_tests tests/CoreTests.cpp)
  target_link_libraries(keeb_tests PRIVATE keeb_ui)
  add_test(NAME core COMMAND keeb_tests "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/config")
  if(WIN32 AND NOT CMAKE_CROSSCOMPILING)
    add_executable(keeb_windows_host_tests tests/WindowsHostTests.cpp)
    target_link_libraries(keeb_windows_host_tests PRIVATE keeb_core)
    add_test(NAME windows_host COMMAND keeb_windows_host_tests "${CMAKE_CURRENT_BINARY_DIR}")
    set_tests_properties(windows_host PROPERTIES TIMEOUT 30)
  endif()
  if(NOT CMAKE_CROSSCOMPILING)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    if(WIN32)
      add_test(NAME windows_native COMMAND Python3::Interpreter
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/windows_native.py" $<TARGET_FILE:keebcode>)
      set_tests_properties(windows_native PROPERTIES TIMEOUT 30)
    else()
      add_test(NAME loopback COMMAND Python3::Interpreter
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/loopback.py" $<TARGET_FILE:keebcode>)
      add_test(NAME remote COMMAND Python3::Interpreter
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/remote_flow.py" $<TARGET_FILE:keebcode>)
      add_test(NAME https_transport COMMAND Python3::Interpreter
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/https_transport.py" $<TARGET_FILE:keebcode>)
      set_tests_properties(loopback remote PROPERTIES TIMEOUT 30)
      set_tests_properties(https_transport PROPERTIES TIMEOUT 30)
    endif()
  endif()
endif()
