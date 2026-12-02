cmake_minimum_required(VERSION 3.24)
project(SurgicalHelmetCalculator LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(calculator_core STATIC src/angular_alignment.cpp)
add_library(calculator::core ALIAS calculator_core)
target_include_directories(calculator_core PUBLIC include)
target_compile_features(calculator_core PUBLIC cxx_std_20)

include(CTest)
if(BUILD_TESTING)
    add_executable(calculator_core_tests tests/angular_alignment_tests.cpp)
    target_link_libraries(calculator_core_tests PRIVATE calculator_core)
    add_test(NAME calculator_core_tests COMMAND calculator_core_tests)
endif()

option(CALCULATOR_BUILD_HOST "Build desktop tracking input and command-line programs" ON)
if(NOT CALCULATOR_BUILD_HOST)
    return()
endif()

add_library(calculator_input src/diagnostic_reader.cpp)
target_include_directories(calculator_input PUBLIC include)

add_executable(calculator_reader src/main.cpp)
target_link_libraries(calculator_reader PRIVATE calculator_input)

find_package(Threads REQUIRED)
add_library(calculator_host_input
    src/input_settings.cpp
    src/tracking_frame.cpp
    src/tracking_csv.cpp
    src/natnet_source.cpp
)
target_include_directories(calculator_host_input PUBLIC include)
target_link_libraries(calculator_host_input PUBLIC calculator_core PRIVATE Threads::Threads)

option(CALCULATOR_ENABLE_NATNET "Build live input when the NatNet SDK is available" ON)
set(NATNET_ROOT "$ENV{HOME}/optitrack/natnet" CACHE PATH "NatNet SDK directory")
if(CALCULATOR_ENABLE_NATNET)
    find_path(NATNET_INCLUDE_DIR NatNetClient.h HINTS "${NATNET_ROOT}/include")
    find_library(NATNET_LIBRARY NatNet HINTS "${NATNET_ROOT}/lib")
endif()
if(CALCULATOR_ENABLE_NATNET AND NATNET_INCLUDE_DIR AND NATNET_LIBRARY)
    target_sources(calculator_host_input PRIVATE src/natnet_frame.cpp)
    target_include_directories(calculator_host_input SYSTEM PRIVATE "${NATNET_INCLUDE_DIR}")
    target_link_libraries(calculator_host_input PRIVATE "${NATNET_LIBRARY}")
    target_compile_definitions(calculator_host_input PRIVATE CALCULATOR_HAS_NATNET=1)
    message(STATUS "Calculator live NatNet input enabled")
else()
    message(STATUS "Calculator replay input enabled; NatNet SDK unavailable or disabled")
endif()

add_executable(calculator_host src/host_main.cpp)
target_link_libraries(calculator_host PRIVATE calculator_host_input)

if(BUILD_TESTING)
    add_executable(calculator_host_input_tests tests/host_input_tests.cpp)
    target_link_libraries(calculator_host_input_tests PRIVATE calculator_host_input)
    add_test(NAME calculator_host_input_tests COMMAND calculator_host_input_tests)

    if(CALCULATOR_ENABLE_NATNET AND NATNET_INCLUDE_DIR AND NATNET_LIBRARY)
        add_executable(calculator_natnet_frame_tests tests/natnet_frame_tests.cpp)
        target_include_directories(calculator_natnet_frame_tests PRIVATE src)
        target_include_directories(calculator_natnet_frame_tests SYSTEM PRIVATE "${NATNET_INCLUDE_DIR}")
        target_link_libraries(calculator_natnet_frame_tests PRIVATE calculator_host_input)
        add_test(NAME calculator_natnet_frame_tests COMMAND calculator_natnet_frame_tests)
    endif()

    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME calculator_host_integration
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/host_integration.py"
                "$<TARGET_FILE:calculator_host>" "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()

    add_executable(calculator_input_tests tests/diagnostic_reader_tests.cpp)
    target_link_libraries(calculator_input_tests PRIVATE calculator_input)
    add_test(NAME calculator_input_tests COMMAND calculator_input_tests)
    add_test(
        NAME calculator_reader_example
        COMMAND calculator_reader "${CMAKE_CURRENT_SOURCE_DIR}/examples/pen_frame.txt"
    )
    set_tests_properties(calculator_reader_example PROPERTIES
        PASS_REGULAR_EXPRESSION "\"frame_number\":266"
    )
endif()
