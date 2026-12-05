cmake_minimum_required(VERSION 3.20)
project(GRIDLegendsProbe LANGUAGES CXX)
set(RESHADE_INCLUDE "" CACHE PATH "ReShade SDK include directory")
add_library(GRIDLegendsProbe SHARED lighting_probe.cpp)
target_include_directories(GRIDLegendsProbe PRIVATE "${RESHADE_INCLUDE}")
target_compile_features(GRIDLegendsProbe PRIVATE cxx_std_17)
set_target_properties(GRIDLegendsProbe PROPERTIES PREFIX "" SUFFIX ".addon64")

add_executable(GRIDCareerRuntimeProbe career_runtime.cpp)
target_compile_features(GRIDCareerRuntimeProbe PRIVATE cxx_std_17)

add_executable(GRIDCameraRuntimeProbe camera_runtime.cpp)
target_compile_features(GRIDCameraRuntimeProbe PRIVATE cxx_std_17)

add_executable(GRIDFovSourceProbe fov_source.cpp)
target_compile_features(GRIDFovSourceProbe PRIVATE cxx_std_17)

add_executable(GRIDCockpitFovAnchor cockpit_anchor.cpp)
target_compile_features(GRIDCockpitFovAnchor PRIVATE cxx_std_17)

add_executable(GRIDChaseCameraWatch chase_watch.cpp)
target_compile_features(GRIDChaseCameraWatch PRIVATE cxx_std_17)

add_executable(GRIDCameraRefs camera_refs.cpp)
target_compile_features(GRIDCameraRefs PRIVATE cxx_std_17)
