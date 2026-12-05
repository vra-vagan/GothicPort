cmake_minimum_required(VERSION 3.24)
project(GothicPort LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(ZLIB REQUIRED)

file(GLOB GP_CORE_SOURCES CONFIGURE_DEPENDS engine/core/src/*.cpp)
add_library(gpcore STATIC ${GP_CORE_SOURCES})
target_include_directories(gpcore PUBLIC engine/core/include)
target_compile_options(gpcore PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(gpcore PUBLIC ZLIB::ZLIB)

add_executable(gptool tools/gptool/main.cpp tools/gptool/png_writer.cpp tools/gptool/script_tools.cpp)
target_link_libraries(gptool PRIVATE gpcore ZLIB::ZLIB)
target_compile_options(gptool PRIVATE -Wall -Wextra)

enable_testing()
file(GLOB GP_TEST_SOURCES CONFIGURE_DEPENDS tests/*.cpp)
add_executable(gptests ${GP_TEST_SOURCES})
target_link_libraries(gptests PRIVATE gpcore)
target_compile_options(gptests PRIVATE -Wall -Wextra)
add_test(NAME gptests COMMAND gptests)
