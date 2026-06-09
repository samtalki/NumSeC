set(CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)
include(cmake/source_of_randomness.cmake)

#find_package(GMP REQUIRED)
# Homebrew keeps openssl@3 keg-only; point FindOpenSSL at it on macOS.
if(NSC_IS_APPLE AND NOT DEFINED OPENSSL_ROOT_DIR)
    execute_process(COMMAND brew --prefix openssl@3
        OUTPUT_VARIABLE OPENSSL_ROOT_DIR OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET)
endif()
find_package(OpenSSL REQUIRED)

find_package(emp-tool REQUIRED)
#find_package(emp-ot REQUIRED)

if (NSC_BUILD_CTRACK)
    add_subdirectory(extern/ctrack)
endif()
if (NSC_USE_KKOT)
    add_subdirectory(extern/SecFloatOTPack)
endif()

add_library(NSC ${NSC_LIBRARY_TYPE} nsc-tables.cpp nsc-tool.cpp nsc-core.cpp nsc-reveal.cpp nsc.cpp
    nsc-extra.cpp)

# Portable flags for every platform.
set(NSC_COMMON_FLAGS
    -std=c++17 -O3 -pthread -faligned-new -fPIC
    -Wno-parentheses-equality -Wno-ignored-attributes
    -Wno-deprecated-declarations -Wno-format -Wno-macro-redefined
)

if(NSC_ARCH_ARM)
    # Apple Silicon: NEON is baseline, no x86 ISA flags. emp maps SSE via sse2neon.
    set(NSC_ARCH_FLAGS -mcpu=native)
else()
    # Linux/x86 (and Intel mac): the original x86 flags.
    set(NSC_ARCH_FLAGS
        -march=native -maes -msse4.2 -mavx -mavx2 -mavx512f -mpclmul -no-pie)
endif()

# PUBLIC applies to NSC's own sources and propagates to consumers (unit-tests).
target_compile_options(NSC PUBLIC ${NSC_COMMON_FLAGS} ${NSC_ARCH_FLAGS})

# PUBLIC so NSC's own sources (which include emp's prg.h) also get the define.
if(USE_RANDOM_DEVICE)
    target_compile_definitions(NSC PUBLIC EMP_USE_RANDOM_DEVICE=1)
else(USE_RANDOM_DEVICE)
    target_compile_options(NSC PUBLIC "-mrdseed")
endif(USE_RANDOM_DEVICE)

# emp-tool's config exports plain variables (not an imported target), so wire its
# include and library dirs explicitly; emp can then live in any prefix, not just
# a default one. EMP-TOOL_INCLUDE_DIRS / EMP-TOOL_LIBRARIES already fold in OpenSSL.
target_include_directories(NSC PUBLIC
    #${GMP_INCLUDE_DIR}
    ${EMP-TOOL_INCLUDE_DIRS}
    ${OPENSSL_INCLUDE_DIR}
)

target_link_libraries(NSC
    #${GMP_LIBRARIES}
    ${EMP-TOOL_LIBRARIES}
    ${OPENSSL_LIBRARIES}
)

if (NSC_BUILD_CTRACK)
    target_link_libraries(NSC ctrack)
endif()
if (NSC_USE_KKOT)
    target_link_libraries(NSC SecFloatOTPack)
endif()

install(TARGETS NSC)


