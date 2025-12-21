set(CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/../cmake)
include(../../cmake/source_of_randomness.cmake)

#find_package(OpenSSL REQUIRED)
#find_package(GMP REQUIRED)

find_package(emp-tool REQUIRED)
#find_package(emp-ot REQUIRED)

add_library(SecFloatOTPack secfloat-ot-pack.cpp)

set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -maes -std=c++17 -march=native -msse4.2 -mavx -mavx2 -mavx512f -mpclmul -pthread -faligned-new -fPIC -no-pie -O3")

target_compile_options(SecFloatOTPack
    INTERFACE
    -std=c++17 -march=native -Wno-parentheses-equality
    -Wno-ignored-attributes -Wno-deprecated-declarations -Wno-format
    -maes -msse4.2 -mavx -mavx2 -mavx512f -mpclmul
    -fPIC -no-pie
    -O3
    -Wno-macro-redefined -pthread -faligned-new
)

if(USE_RANDOM_DEVICE)
    target_compile_definitions(SecFloatOTPack INTERFACE EMP_USE_RANDOM_DEVICE=1)
else(USE_RANDOM_DEVICE)
    target_compile_options(SecFloatOTPack INTERFACE "-mrdseed")
endif(USE_RANDOM_DEVICE)

target_include_directories(SecFloatOTPack INTERFACE
    ${GMP_INCLUDE_DIR}
    ${OPENSSL_INCLUDE_DIR}
)

target_link_libraries(SecFloatOTPack
    ${GMP_LIBRARIES}
    ${OPENSSL_LIBRARIES}
    emp-tool
    #emp-ot
)

install(TARGETS SecFloatOTPack)
