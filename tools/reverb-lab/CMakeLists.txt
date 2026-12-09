cmake_minimum_required(VERSION 3.25)
project(TimeLooperReverbLab LANGUAGES CXX)

add_library(reverb_engine STATIC Reverb.cpp)
target_compile_features(reverb_engine PUBLIC cxx_std_20)

add_executable(reverb-render Render.cpp)
target_link_libraries(reverb-render PRIVATE reverb_engine)

add_executable(reverb-tests Tests.cpp)
target_link_libraries(reverb-tests PRIVATE reverb_engine)

foreach(target reverb_engine reverb-render reverb-tests)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /WX /fp:precise)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror -fno-fast-math -ffp-contract=off)
    endif()
endforeach()

enable_testing()
add_test(NAME reverb-engine COMMAND reverb-tests)
add_test(NAME reverb-render COMMAND reverb-render "${CMAKE_CURRENT_BINARY_DIR}/test-renders" --test)
