# Reference CMake project for librecentsclear.so (api 35, arm64-v8a).
# The checked-in prebuilt app/src/main/jniLibs/arm64-v8a/librecentsclear.so is built
# with scripts/build-native.sh (same flags, no CMake needed).
cmake_minimum_required(VERSION 3.22.1)
project(RecentsClearNative LANGUAGES CXX)

add_library(recentsclear SHARED recents_clear.cpp)
target_compile_features(recentsclear PRIVATE cxx_std_20)
target_compile_options(recentsclear PRIVATE
    -O2 -fvisibility=hidden -fno-exceptions -fno-rtti
    -Wall -Wextra -Werror)
target_link_options(recentsclear PRIVATE
    -Wl,-z,max-page-size=16384 -Wl,--gc-sections -Wl,-s)
target_link_libraries(recentsclear PRIVATE android log dl)
