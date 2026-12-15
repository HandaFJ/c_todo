cmake_minimum_required(VERSION 3.16)
project(todo_gtk4_lab C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

find_package(PkgConfig REQUIRED)
pkg_check_modules(GTK4 REQUIRED IMPORTED_TARGET gtk4)

add_executable(todo_gtk4
    src/main.c
)

target_link_libraries(todo_gtk4 PRIVATE
    PkgConfig::GTK4
)

target_compile_options(todo_gtk4 PRIVATE
    -Wall
    -Wextra
    -g
)