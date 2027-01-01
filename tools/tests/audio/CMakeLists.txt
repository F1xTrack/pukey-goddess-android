cmake_minimum_required(VERSION 3.22.1)

project(audio_test C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_executable(audio_test
    audio_test.c
    ../../../app/src/main/cpp/platform/android_audio.c
)

target_include_directories(audio_test PRIVATE
    ../../../app/src/main/cpp
    ../../../app/src/main/cpp/platform
)

target_compile_options(audio_test PRIVATE -Wall -Wextra)

target_link_libraries(audio_test aaudio log)