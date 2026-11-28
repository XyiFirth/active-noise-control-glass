cmake_minimum_required(VERSION 3.22.1)
project(focusxr LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# OpenXR loader from the org.khronos.openxr:openxr_loader_for_android AAR (prefab).
find_package(OpenXR REQUIRED CONFIG)

add_library(native_app_glue STATIC
    ${ANDROID_NDK}/sources/android/native_app_glue/android_native_app_glue.c)
target_include_directories(native_app_glue PUBLIC
    ${ANDROID_NDK}/sources/android/native_app_glue)

add_library(focusxr SHARED
    main.cpp
    renderer.cpp
    camera_feed.cpp
    jni_bridge.cpp)

# Vendored OpenXR 1.1.65 headers come first: they are newer than the headers in the loader AAR.
target_include_directories(focusxr BEFORE PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/openxr/include
    ${CMAKE_CURRENT_SOURCE_DIR})

target_compile_options(focusxr PRIVATE -Wall -Wno-unused-parameter)

# NativeActivity looks this symbol up by name; keep it from being dropped.
target_link_options(focusxr PRIVATE "-u" "ANativeActivity_onCreate")

target_link_libraries(focusxr
    native_app_glue
    OpenXR::openxr_loader
    android
    log
    EGL
    GLESv3
    camera2ndk
    mediandk
    jnigraphics)
