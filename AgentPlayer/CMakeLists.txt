cmake_minimum_required(VERSION 3.20)

project(AgentPlayer VERSION 0.1.0 LANGUAGES CXX)

if(PROJECT_SOURCE_DIR STREQUAL PROJECT_BINARY_DIR)
  message(FATAL_ERROR "Use an out-of-source build, for example: cmake -S . -B build")
endif()

option(AGENTPLAYER_WARNINGS_AS_ERRORS "Treat AgentPlayer compiler warnings as errors" OFF)
option(AGENTPLAYER_BUILD_TESTS "Build offline bridge and recovery tests" OFF)

# No downloads and no AzerothCore link dependency. A standalone checkout may override this header path.
find_package(CURL REQUIRED)
find_package(Threads REQUIRED)
find_package(SQLite3 REQUIRED)
find_path(AGENTPLAYER_JSON_INCLUDE_DIR nlohmann/json.hpp
  HINTS "${CMAKE_CURRENT_SOURCE_DIR}/../modules/mod-ollama-chat/deps"
  REQUIRED
)

add_library(agentplayer_core STATIC
  src/Core/AdapterRegistry.cpp
  src/App/CommandLine.cpp
  src/Protocol/Action.cpp
  src/Adapters/HttpTransport.cpp
  src/Adapters/WowAdapter.cpp
  src/Adapters/ChatModelProvider.cpp
  src/Planning/TaskPlanner.cpp
  src/Runtime/ManagedSession.cpp
  src/Runtime/AccountMemory.cpp
  src/Runtime/ActionJournal.cpp
  src/Runtime/ActionExecutor.cpp
  src/App/BridgeCommand.cpp
)
add_library(AgentPlayer::Core ALIAS agentplayer_core)

target_compile_features(agentplayer_core PUBLIC cxx_std_20)
set_target_properties(agentplayer_core PROPERTIES CXX_EXTENSIONS OFF)
target_include_directories(agentplayer_core PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:include>"
)
target_include_directories(agentplayer_core SYSTEM PRIVATE "${AGENTPLAYER_JSON_INCLUDE_DIR}")
target_link_libraries(agentplayer_core PRIVATE CURL::libcurl Threads::Threads SQLite::SQLite3)
if(WIN32)
  target_compile_definitions(agentplayer_core PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

add_executable(agentplayer-core apps/core/main.cpp)
add_executable(agentplayer-adapter apps/adapter-worker/main.cpp)

foreach(target IN ITEMS agentplayer_core agentplayer-core agentplayer-adapter)
  set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
    if(AGENTPLAYER_WARNINGS_AS_ERRORS)
      target_compile_options(${target} PRIVATE /WX)
    endif()
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    if(AGENTPLAYER_WARNINGS_AS_ERRORS)
      target_compile_options(${target} PRIVATE -Werror)
    endif()
  endif()
endforeach()

if(AGENTPLAYER_BUILD_TESTS)
  enable_testing()
  add_executable(agentplayer-offline-tests tests/BridgeTests.cpp)
  target_link_libraries(agentplayer-offline-tests PRIVATE AgentPlayer::Core)
  target_include_directories(agentplayer-offline-tests SYSTEM PRIVATE "${AGENTPLAYER_JSON_INCLUDE_DIR}")
  add_test(NAME agentplayer-offline COMMAND agentplayer-offline-tests)
endif()

target_link_libraries(agentplayer-core PRIVATE AgentPlayer::Core)
target_link_libraries(agentplayer-adapter PRIVATE AgentPlayer::Core)

include(GNUInstallDirs)
install(TARGETS agentplayer_core agentplayer-core agentplayer-adapter
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)
install(DIRECTORY include/ DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
install(FILES README.md LICENSE DESTINATION "${CMAKE_INSTALL_DOCDIR}")
install(DIRECTORY docs/ DESTINATION "${CMAKE_INSTALL_DOCDIR}/docs")
install(FILES config/wow.example.json config/wow-managed.example.json
  protocol/examples/wow-move.json protocol/examples/hunt-three.json protocol/examples/buff-group.json
  DESTINATION "${CMAKE_INSTALL_DATADIR}/agentplayer/examples"
)
