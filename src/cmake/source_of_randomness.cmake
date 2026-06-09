OPTION(USE_RANDOM_DEVICE "Use std::random_device instead of x86 rdseed" OFF)

if(NSC_ARCH_ARM OR NSC_IS_APPLE)
    # No x86 RDSEED on Apple / arm64: force random_device and skip the probe
    # (x86intrin.h / _rdseed64_step / -mrdseed do not exist here).
    set(USE_RANDOM_DEVICE ON)
    message("-- Source of Randomness: random_device (Apple/arm64)")
else()
    set(CMAKE_C_FLAGS "-mrdseed")

    # Use rdseed if available
    unset(RDSEED_COMPILE_RESULT CACHE)
    unset(RDSEED_RUN_RESULT CACHE)
    file(WRITE ${CMAKE_SOURCE_DIR}/rdseedtest.c "#include <stdio.h>\n#include <x86intrin.h>\nint main(){\nunsigned long long r;\n_rdseed64_step(&r);\nreturn 0;\n}\n")
    try_run(RDSEED_RUN_RESULT RDSEED_COMPILE_RESULT ${CMAKE_BINARY_DIR} ${CMAKE_SOURCE_DIR}/rdseedtest.c CMAKE_FLAGS ${CMAKE_C_FLAGS})
    file(REMOVE ${CMAKE_SOURCE_DIR}/rdseedtest.c)

    cmake_policy(SET CMP0012 NEW)
    IF(NOT ${RDSEED_COMPILE_RESULT})
            set(USE_RANDOM_DEVICE ON)
    ELSE(NOT ${RDSEED_COMPILE_RESULT})
        string(COMPARE EQUAL "${RDSEED_RUN_RESULT}" "0" RDSEED_RUN_SUCCESS)
            IF(NOT ${RDSEED_RUN_SUCCESS})
                    set(USE_RANDOM_DEVICE ON)
            ELSE(NOT ${RDSEED_RUN_SUCCESS})
                    set(USE_RANDOM_DEVICE OFF)
            ENDIF(NOT ${RDSEED_RUN_SUCCESS})
    ENDIF(NOT ${RDSEED_COMPILE_RESULT})

    IF(${USE_RANDOM_DEVICE})
        message("${Red}-- Source of Randomness: random_device${ColourReset}")
    ELSE(${USE_RANDOM_DEVICE})
        message("${Green}-- Source of Randomness: rdseed${ColourReset}")
    ENDIF(${USE_RANDOM_DEVICE})
endif()
