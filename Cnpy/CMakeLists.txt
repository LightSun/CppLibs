cmake_minimum_required(VERSION 3.5)

project(Cnpy LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_POSITION_INDEPENDENT_CODE TRUE)

add_subdirectory(zlib-1.3.1/)
include_directories(zlib-1.3.1/)

## lib
file(GLOB_RECURSE SRC_CNPY
    src/*.h
    src/*.cpp
    )

add_library(Cnpy SHARED
    ${SRC_CNPY}
    )
target_link_libraries(Cnpy PRIVATE zlibstatic)
## demo
add_executable(CnpyDemo main.c)
