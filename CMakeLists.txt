cmake_minimum_required(VERSION 3.10)
project(bad-apple-player)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(OpenCV REQUIRED COMPONENTS core imgproc imgcodecs)
find_package(SDL2 REQUIRED)

include_directories(${OpenCV_INCLUDE_DIRS})
include_directories(${SDL2_INCLUDE_DIRS})

add_executable(bad-apple main.cpp)
target_link_libraries(bad-apple 
    opencv_core 
    opencv_imgproc 
    opencv_imgcodecs 
    ${SDL2_LIBRARIES} 
    SDL2_mixer 
    pthread
)
