cmake_minimum_required(VERSION 3.16)
project(ncp LANGUAGES C CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# -----------------------------
# Options (ONLY 3)
# -----------------------------
option(NCP_BUILD_TESTS "Build NCP unit tests" ON) # Default
option(NCP_PLATFORM_STM32 "Enable STM32 platform adapters" OFF)
option(NCP_PLATFORM_LINUX "Enable Linux platform adapters" OFF)

# -----------------------------
# Core library (platform-agnostic)
# -----------------------------
add_library(ncp_core STATIC
  src/ncp.cpp
  src/ncp_packet.cpp
  src/ncp_crc.cpp
)

target_include_directories(ncp_core PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_features(ncp_core PUBLIC cxx_std_17)

# Optional alias
add_library(ncp ALIAS ncp_core)

# -----------------------------
# STM32 platform adapters
# -----------------------------
if(NCP_PLATFORM_STM32)

  # STM32 HAL headers are supplied by the consuming firmware project.
  set(NCP_STM32_HAL_INCLUDE_DIRS "" CACHE STRING "STM32 HAL/CMSIS include directories")
  set(NCP_STM32_HAL_FAMILY "G4" CACHE STRING "STM32 HAL family used by the adapter (G4 or H7)")
  set_property(CACHE NCP_STM32_HAL_FAMILY PROPERTY STRINGS G4 H7)

  # CAN/FDCAN adapter: platform/stm32/can/ncp_link_can_stm32.hpp/.cpp
  add_library(ncp_platform_stm32_can STATIC
    platform/stm32/can/ncp_link_can_stm32.cpp
  )
  target_link_libraries(ncp_platform_stm32_can PUBLIC ncp_core)
  target_include_directories(ncp_platform_stm32_can PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/stm32/can
    ${NCP_STM32_HAL_INCLUDE_DIRS}
  )
  target_compile_features(ncp_platform_stm32_can PUBLIC cxx_std_17)
  if(NCP_STM32_HAL_FAMILY STREQUAL "H7")
    target_compile_definitions(ncp_platform_stm32_can PUBLIC NCP_STM32_HAL_H7=1)
  elseif(NOT NCP_STM32_HAL_FAMILY STREQUAL "G4")
    message(FATAL_ERROR "NCP_STM32_HAL_FAMILY must be G4 or H7")
  endif()

  # Callable examples for a CubeMX firmware main loop (no competing main()).
  add_library(ncp_examples_stm32_can STATIC
    examples/socketcanstm_rx.cpp
    examples/socketcanstm_tx.cpp
  )
  target_link_libraries(ncp_examples_stm32_can PUBLIC ncp_platform_stm32_can)
  target_include_directories(ncp_examples_stm32_can PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/examples
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/stm32/can
    ${NCP_STM32_HAL_INCLUDE_DIRS}
  )
  target_compile_features(ncp_examples_stm32_can PUBLIC cxx_std_17)

  # Future STM32 adapters go here without new options:
  # add_library(ncp_platform_stm32_uart STATIC platform/stm32/uart/ncp_link_uart_stm32.cpp)
  # target_link_libraries(ncp_platform_stm32_uart PUBLIC ncp_core)
  # target_include_directories(ncp_platform_stm32_uart PUBLIC include platform/stm32/uart)

endif()

# -----------------------------
# Linux platform adapters
# -----------------------------
if(NCP_PLATFORM_LINUX)

  # CAN Adapter on Linux using SocketCAN
  # Files: platform/linux/socketcan/ncp_link_socketcan_linux.hpp/.cpp
  add_library(ncp_platform_linux_socketcan STATIC
    platform/linux/socketcan/ncp_link_socketcan_linux.cpp
  )
  target_link_libraries(ncp_platform_linux_socketcan PUBLIC ncp_core)
  target_include_directories(ncp_platform_linux_socketcan PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/platform/linux/socketcan
  )
  target_compile_features(ncp_platform_linux_socketcan PUBLIC cxx_std_17)


  add_executable(ncp_socketcan_rx examples/socketcan_rx.cpp)
  target_link_libraries(ncp_socketcan_rx PRIVATE ncp_core ncp_platform_linux_socketcan)
  target_include_directories(ncp_socketcan_rx PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_compile_features(ncp_socketcan_rx PRIVATE cxx_std_17)

  add_executable(ncp_socketcan_tx examples/socketcan_tx.cpp)
  target_link_libraries(ncp_socketcan_tx PRIVATE ncp_core ncp_platform_linux_socketcan)
  target_include_directories(ncp_socketcan_tx PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_compile_features(ncp_socketcan_tx PRIVATE cxx_std_17)

endif()

# -----------------------------
# Tests
# -----------------------------
if(NCP_BUILD_TESTS)
  enable_testing()

  add_executable(test_packet tests/test_packet.cpp)
  target_link_libraries(test_packet PRIVATE ncp_core)
  target_include_directories(test_packet PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
  target_compile_features(test_packet PRIVATE cxx_std_17)
  add_test(NAME test_packet COMMAND test_packet)

  add_executable(test_ncp_loopback tests/test_ncp_loopback.cpp)
  target_link_libraries(test_ncp_loopback PRIVATE ncp_core)
  target_include_directories(test_ncp_loopback PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
  )
  target_compile_features(test_ncp_loopback PRIVATE cxx_std_17)
  add_test(NAME test_ncp_loopback COMMAND test_ncp_loopback)

  add_executable(test_policy tests/test_policy.cpp)
  target_link_libraries(test_policy PRIVATE ncp_core)
  target_include_directories(test_policy PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
  )
  target_compile_features(test_policy PRIVATE cxx_std_17)
  add_test(NAME test_policy COMMAND test_policy)

endif()
