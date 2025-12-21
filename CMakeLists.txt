cmake_minimum_required (VERSION 3.3.2)

project (NumSeC)
set(NAME "NumSeC")

if (CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    add_compile_options(-w)
endif()

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(NSC_USE_LFSR "Use LFSR for faster rOT to OT conversion" ON)
message(STATUS "Option: NSC_USE_LFSR = ${NSC_USE_LFSR}")

option(NSC_USE_KKOT "Use KKOT instead of Ferret" OFF)
message(STATUS "Option: NSC_USE_KKOT = ${NSC_USE_KKOT}")

option(NSC_BUILD_CTRACK "Build CTRACK dependency (optional)" OFF)
message(STATUS "Option: BUILD_CTRACK = ${NSC_BUILD_CTRACK}")

option(NSC_BUILD_SHARED "Build NumSeC as a shared library" ON)
message(STATUS "Option: NSC_BUILD_SHARED = ${NSC_BUILD_SHARED}")

option(NSC_BUILD_TESTS "Build tests" ON)
message(STATUS "Option: BUILD_TESTS = ${NSC_BUILD_TESTS}")

set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

if (NSC_USE_LFSR)
    add_compile_definitions(NSC_USE_LFSR=1)
endif()

if (NSC_USE_KKOT)
    add_compile_definitions(NSC_USE_KKOT=1)
endif()

if (NSC_BUILD_CTRACK)
    add_compile_definitions(NSC_BUILD_CTRACK=1)
endif()

if (NSC_BUILD_SHARED)
    set(NSC_LIBRARY_TYPE SHARED)
else()
    set(NSC_LIBRARY_TYPE STATIC)
endif()

add_subdirectory(src)

if (NSC_BUILD_TESTS)
    add_subdirectory(tests)
endif()

add_compile_options(-march=native)


set(INSTALL_DIR "${CMAKE_INSTALL_PREFIX}")
set(BUILD_DIR "${PROJECT_SOURCE_DIR}/build")
