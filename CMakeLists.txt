cmake_minimum_required(VERSION 3.16)

option(CMAKE_EXPORT_COMPILE_COMMANDS "Export compiler flags for clangd" ON)
project(simple_dart VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

find_package(OpenCV REQUIRED COMPONENTS core imgproc imgcodecs videoio dnn)
find_package(yaml-cpp REQUIRED)
find_package(Threads REQUIRED)
find_package(OpenVINO REQUIRED COMPONENTS Runtime HINTS /usr/local/runtime/cmake)

if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
  set(MV_ARCH amd64)
  set(FOXGLOVE_ARCH x64)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
  set(MV_ARCH arm64)
  set(FOXGLOVE_ARCH arm64)
else()
  message(FATAL_ERROR "Bundled MindVision SDK supports only amd64/arm64")
endif()
set(MV_SDK "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/mindvision")
add_library(mindvision SHARED IMPORTED)
set_target_properties(mindvision PROPERTIES
  IMPORTED_LOCATION "${MV_SDK}/lib/${MV_ARCH}/libMVSDK.so"
  INTERFACE_INCLUDE_DIRECTORIES "${MV_SDK}/include")

set(FOXGLOVE_SDK "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/foxglove_${FOXGLOVE_ARCH}")
file(GLOB FOXGLOVE_SOURCES CONFIGURE_DEPENDS
  "${FOXGLOVE_SDK}/src/*.cpp"
  "${FOXGLOVE_SDK}/src/server/*.cpp")
add_library(foxglove_sdk STATIC ${FOXGLOVE_SOURCES})
target_compile_features(foxglove_sdk PUBLIC cxx_std_20)
target_include_directories(foxglove_sdk SYSTEM PUBLIC "${FOXGLOVE_SDK}/include")
target_link_libraries(foxglove_sdk PUBLIC "${FOXGLOVE_SDK}/lib/libfoxglove.a" Threads::Threads)

add_library(dart_core
  tools/config.cpp
  tasks/aimer/aimer.cpp
  tasks/aimer/box_center_estimator.cpp
  io/serial/protocol.cpp
  io/serial/uart.cpp
  io/serial/service.cpp
  io/camera/camera.cpp
  io/camera/camera_stream.cpp
  tasks/detector/detector.cpp)
target_include_directories(dart_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" ${OpenCV_INCLUDE_DIRS})
target_link_libraries(dart_core
  PUBLIC ${OpenCV_LIBS} yaml-cpp Threads::Threads openvino::runtime
  PRIVATE mindvision)
target_compile_options(dart_core PRIVATE -Wall -Wextra -Wpedantic)

add_executable(simple_dart
  src/main.cpp
  src/command_line.cpp
  src/runtime.cpp
  tools/exiter.cpp
  tools/frame_stats.cpp
  tools/foxglove_visualizer.cpp)
target_link_libraries(simple_dart PRIVATE dart_core foxglove_sdk)
target_compile_definitions(simple_dart PRIVATE
  DART_DEFAULT_CONFIG="${CMAKE_CURRENT_SOURCE_DIR}/configs/default.yaml")
# 随可执行文件安装厂商 SDK，无需在系统中全局安装。
set_target_properties(simple_dart PROPERTIES
  INSTALL_RPATH "$ORIGIN/../lib"
  INSTALL_RPATH_USE_LINK_PATH TRUE)

install(TARGETS simple_dart RUNTIME DESTINATION bin)
install(FILES "${MV_SDK}/lib/${MV_ARCH}/libMVSDK.so" DESTINATION lib)
install(DIRECTORY configs assets thirdparty DESTINATION .)
install(DIRECTORY docs DESTINATION . OPTIONAL)
install(FILES README.md DESTINATION . OPTIONAL)
install(PROGRAMS scripts/run.sh DESTINATION scripts)

include(CTest)
if(BUILD_TESTING)
  add_executable(dart_tests tests/core_tests.cpp)
  target_link_libraries(dart_tests PRIVATE dart_core util)
  target_link_options(dart_tests PRIVATE -Wl,--wrap=write)
  target_compile_definitions(dart_tests PRIVATE DART_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME core COMMAND dart_tests)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  add_test(NAME offline_serial
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/offline_serial.py"
      "$<TARGET_FILE:simple_dart>" "${CMAKE_CURRENT_SOURCE_DIR}")
  set_tests_properties(offline_serial PROPERTIES TIMEOUT 90)

  add_test(NAME foxglove_stream
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/foxglove_stream.py"
      "$<TARGET_FILE:simple_dart>" "${CMAKE_CURRENT_SOURCE_DIR}")
  set_tests_properties(foxglove_stream PROPERTIES TIMEOUT 30)

  add_executable(reference_compare tests/reference_compare.cpp tests/reference/reference_infer.cpp)
  target_link_libraries(reference_compare PRIVATE dart_core)
  target_include_directories(reference_compare PRIVATE tests)
  target_compile_definitions(reference_compare PRIVATE DART_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME reference_parity COMMAND reference_compare)
  set_tests_properties(reference_parity PROPERTIES TIMEOUT 90)

  add_executable(camera_sdk_tests tests/camera_sdk_tests.cpp io/camera/camera.cpp)
  target_include_directories(camera_sdk_tests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}" "${MV_SDK}/include" ${OpenCV_INCLUDE_DIRS})
  target_link_libraries(camera_sdk_tests PRIVATE ${OpenCV_LIBS})
  add_test(NAME camera_sdk_ownership COMMAND camera_sdk_tests)
endif()
