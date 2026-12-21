add_executable(tp380z_board_test tp380z_board_test.c)
target_include_directories(tp380z_board_test PRIVATE
    ${PROJECT_SOURCE_DIR}/src/include
    ${PROJECT_SOURCE_DIR}/src/cpu
    ${PROJECT_BINARY_DIR}/src/include
)
target_compile_options(tp380z_board_test PRIVATE
    $<$<C_COMPILER_ID:GNU,Clang,AppleClang>:-Wall;-Wextra;-Wno-unused-parameter;-Wno-sign-compare;-ffunction-sections;-fdata-sections>
)
target_link_options(tp380z_board_test PRIVATE
    $<$<PLATFORM_ID:Darwin>:-Wl,-dead_strip>
    $<$<AND:$<NOT:$<PLATFORM_ID:Darwin>>,$<C_COMPILER_ID:GNU,Clang>>:-Wl,--gc-sections>
)
add_test(NAME Machine.TP380ZBoard COMMAND tp380z_board_test)
