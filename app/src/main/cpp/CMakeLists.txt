cmake_minimum_required(VERSION 3.22.1)
project(maersel)
add_library(native_app_glue STATIC ${ANDROID_NDK}/sources/android/native_app_glue/android_native_app_glue.c)
target_include_directories(native_app_glue PUBLIC ${ANDROID_NDK}/sources/android/native_app_glue)
add_library(maersel SHARED main.cpp)
target_compile_features(maersel PRIVATE cxx_std_17)
target_link_libraries(maersel android log jnigraphics EGL GLESv2 native_app_glue)
# NativeActivity discovers this exported entry point at runtime; force the
# static native_app_glue object into the shared library during linking.
target_link_options(maersel PRIVATE "-Wl,-u,ANativeActivity_onCreate")
