cmake_minimum_required(VERSION 3.20)

project(AgentPlayer VERSION 0.1.0 LANGUAGES CXX)

if(PROJECT_SOURCE_DIR STREQUAL PROJECT_BINARY_DIR)
  message(FATAL_ERROR "Use an out-of-source build, for example: cmake -S . -B build")
endif()

option(AGENTPLAYER_WARNINGS_AS_ERRORS "Treat AgentPlayer compiler warnings as errors" OFF)

add_library(agentplayer_core STATIC
  src/Core/AdapterRegistry.cpp
  src/App/CommandLine.cpp
  src/Protocol/Action.cpp
)
add_library(AgentPlayer::Core ALIAS agentplayer_core)

target_compile_features(agentplayer_core PUBLIC cxx_std_20)
set_target_properties(agentplayer_core PROPERTIES CXX_EXTENSIONS OFF)
target_include_directories(agentplayer_core PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:include>"
)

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

target_link_libraries(agentplayer-core PRIVATE AgentPlayer::Core)
target_link_libraries(agentplayer-adapter PRIVATE AgentPlayer::Core)

include(GNUInstallDirs)
install(TARGETS agentplayer_core agentplayer-core agentplayer-adapter
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)
install(DIRECTORY include/ DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
