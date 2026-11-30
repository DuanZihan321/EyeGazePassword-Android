cmake_minimum_required(VERSION 3.22.1)

project(gaze LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 使用项目根目录下的 OpenCV Android SDK（把 opencv-4.x.x-android-sdk/sdk 复制成 opencv/）
set(OpenCV_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../../opencv/native/jni")
find_package(OpenCV REQUIRED)

add_library(gaze SHARED
    mobile_core.cpp
    jni.cpp
    core/GazeTracker.cpp
    core/PupilDetector.cpp
    core/Password.cpp
    core/Sha256.cpp
)

target_include_directories(gaze PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/core
    ${OpenCV_INCLUDE_DIRS}
)

target_link_libraries(gaze ${OpenCV_LIBS} log)
