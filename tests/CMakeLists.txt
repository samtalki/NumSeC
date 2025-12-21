add_executable(unit-tests
    "unit-tests.cpp"
)
target_include_directories(unit-tests PUBLIC
    ${PROJECT_SOURCE_DIR}/src
)
target_link_libraries(unit-tests
    NSC
)
install(TARGETS unit-tests)

