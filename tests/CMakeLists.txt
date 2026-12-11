include(FetchContent)

FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        v3.8.1
    GIT_SHALLOW    TRUE
)

FetchContent_MakeAvailable(Catch2)

add_executable(lobsim_tests
    unit/book_test.cpp
    unit/lesson1_worked_example_test.cpp
    unit/lesson1_hand_simulation_test.cpp
    unit/order_types_test.cpp
)

target_link_libraries(lobsim_tests
    PRIVATE
        lobsim_core
        Catch2::Catch2WithMain
)

target_link_libraries(lobsim_tests
    PRIVATE
        lobsim_warnings
)

# Newer Clang warns about Catch2's use of __COUNTER__ under -Wpedantic.
# Only pass the suppression to compilers that know the flag.
# It is set on the source files, not the target: options inherited from
# lobsim_warnings come after the target's own options, so its -Wpedantic would
# re-enable the warning. Source-file options are placed last.
include(CheckCXXCompilerFlag)
check_cxx_compiler_flag(-Wno-c2y-extensions LOBSIM_HAS_WNO_C2Y_EXTENSIONS)
if(LOBSIM_HAS_WNO_C2Y_EXTENSIONS)
    get_target_property(lobsim_test_sources lobsim_tests SOURCES)
    set_property(SOURCE ${lobsim_test_sources} APPEND PROPERTY COMPILE_OPTIONS
                 -Wno-c2y-extensions)
endif()

include(Catch)
catch_discover_tests(lobsim_tests)
