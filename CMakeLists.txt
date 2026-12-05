cmake_minimum_required(VERSION 3.20)
project(F125Enhanced LANGUAGES CXX)
set(RESHADE_INCLUDE "" CACHE PATH "ReShade SDK include directory")
set(DXC_EXECUTABLE "" CACHE FILEPATH "Path to dxc.exe")
if(NOT DXC_EXECUTABLE)
  find_program(DXC_FOUND dxc REQUIRED)
  set(DXC_EXECUTABLE "${DXC_FOUND}")
endif()
set(SHADER "${CMAKE_CURRENT_SOURCE_DIR}/shaders/cas_bypass.hlsl")
set(GEN "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${GEN}")
foreach(mode IN ITEMS resize copy)
  set(extra)
  if(mode STREQUAL "copy")
    set(extra -D SHARPEN_ONLY=1)
  endif()
  add_custom_command(OUTPUT "${GEN}/cas_${mode}.h"
    COMMAND "${DXC_EXECUTABLE}" -T cs_6_6 -E main -O3 ${extra} -Fo "${GEN}/cas_${mode}.dxil" -Fh "${GEN}/cas_${mode}.h" -Vn "cas_${mode}" "${SHADER}"
    DEPENDS "${SHADER}" VERBATIM)
endforeach()
add_custom_command(OUTPUT "${GEN}/sharp_resize_10.h"
 COMMAND "${DXC_EXECUTABLE}" -T cs_6_6 -E main -O3 -D CUSTOM_SHARPEN=10 -Fh "${GEN}/sharp_resize_10.h" -Vn sharp_resize_10 "${SHADER}"
 DEPENDS "${SHADER}" VERBATIM)
add_custom_command(OUTPUT "${GEN}/sharp_resize_20.h"
 COMMAND "${DXC_EXECUTABLE}" -T cs_6_6 -E main -O3 -D CUSTOM_SHARPEN=20 -Fh "${GEN}/sharp_resize_20.h" -Vn sharp_resize_20 "${SHADER}"
 DEPENDS "${SHADER}" VERBATIM)
add_custom_command(OUTPUT "${GEN}/sharp_resize_30.h"
 COMMAND "${DXC_EXECUTABLE}" -T cs_6_6 -E main -O3 -D CUSTOM_SHARPEN=30 -Fh "${GEN}/sharp_resize_30.h" -Vn sharp_resize_30 "${SHADER}"
 DEPENDS "${SHADER}" VERBATIM)
add_custom_command(OUTPUT "${GEN}/sharp_resize_40.h"
 COMMAND "${DXC_EXECUTABLE}" -T cs_6_6 -E main -O3 -D CUSTOM_SHARPEN=40 -Fh "${GEN}/sharp_resize_40.h" -Vn sharp_resize_40 "${SHADER}"
 DEPENDS "${SHADER}" VERBATIM)
add_custom_command(OUTPUT "${GEN}/sharp_resize_50.h"
 COMMAND "${DXC_EXECUTABLE}" -T cs_6_6 -E main -O3 -D CUSTOM_SHARPEN=50 -Fh "${GEN}/sharp_resize_50.h" -Vn sharp_resize_50 "${SHADER}"
 DEPENDS "${SHADER}" VERBATIM)
add_custom_command(OUTPUT "${GEN}/sharp_resize_60.h"
 COMMAND "${DXC_EXECUTABLE}" -T cs_6_6 -E main -O3 -D CUSTOM_SHARPEN=60 -Fh "${GEN}/sharp_resize_60.h" -Vn sharp_resize_60 "${SHADER}"
 DEPENDS "${SHADER}" VERBATIM)
add_custom_command(OUTPUT "${GEN}/sharp_resize_70.h"
 COMMAND "${DXC_EXECUTABLE}" -T cs_6_6 -E main -O3 -D CUSTOM_SHARPEN=70 -Fh "${GEN}/sharp_resize_70.h" -Vn sharp_resize_70 "${SHADER}"
 DEPENDS "${SHADER}" VERBATIM)
add_custom_command(OUTPUT "${GEN}/sharp_resize_80.h"
 COMMAND "${DXC_EXECUTABLE}" -T cs_6_6 -E main -O3 -D CUSTOM_SHARPEN=80 -Fh "${GEN}/sharp_resize_80.h" -Vn sharp_resize_80 "${SHADER}"
 DEPENDS "${SHADER}" VERBATIM)
add_custom_command(OUTPUT "${GEN}/sharp_resize_90.h"
 COMMAND "${DXC_EXECUTABLE}" -T cs_6_6 -E main -O3 -D CUSTOM_SHARPEN=90 -Fh "${GEN}/sharp_resize_90.h" -Vn sharp_resize_90 "${SHADER}"
 DEPENDS "${SHADER}" VERBATIM)
add_custom_command(OUTPUT "${GEN}/sharp_resize_100.h"
 COMMAND "${DXC_EXECUTABLE}" -T cs_6_6 -E main -O3 -D CUSTOM_SHARPEN=100 -Fh "${GEN}/sharp_resize_100.h" -Vn sharp_resize_100 "${SHADER}"
 DEPENDS "${SHADER}" VERBATIM)
add_custom_command(OUTPUT "${GEN}/sharp_copy_10.h"
 COMMAND "${DXC_EXECUTABLE}" -T cs_6_6 -E main -O3 -D SHARPEN_ONLY=1 -D CUSTOM_SHARPEN=10 -Fh "${GEN}/sharp_copy_10.h" -Vn sharp_copy_10 "${SHADER}"
 DEPENDS "${SHADER}" VERBATIM)
add_custom_command(OUTPUT "${GEN}/sharp_copy_20.h"
 COMMAND "${DXC_EXECUTABLE}" -T cs_6_6 -E main -O3 -D SHARPEN_ONLY=1 -D CUSTOM_SHARPEN=20 -Fh "${GEN}/sharp_copy_20.h" -Vn sharp_copy_20 "${SHADER}"
 DEPENDS "${SHADER}" VERBATIM)
add_custom_command(OUTPUT "${GEN}/sharp_copy_30.h"
 COMMAND "${DXC_EXECUTABLE}" -T cs_6_6 -E main -O3 -D SHARPEN_ONLY=1 -D CUSTOM_SHARPEN=30 -Fh "${GEN}/sharp_copy_30.h" -Vn sharp_copy_30 "${SHADER}"
 DEPENDS "${SHADER}" VERBATIM)
add_custom_command(OUTPUT "${GEN}/sharp_copy_40.h"
 COMMAND "${DXC_EXECUTABLE}" -T cs_6_6 -E main -O3 -D SHARPEN_ONLY=1 -D CUSTOM_SHARPEN=40 -Fh "${GEN}/sharp_copy_40.h" -Vn sharp_copy_40 "${SHADER}"
 DEPENDS "${SHADER}" VERBATIM)
add_custom_command(OUTPUT "${GEN}/sharp_copy_50.h"
 COMMAND "${DXC_EXECUTABLE}" -T cs_6_6 -E main -O3 -D SHARPEN_ONLY=1 -D CUSTOM_SHARPEN=50 -Fh "${GEN}/sharp_copy_50.h" -Vn sharp_copy_50 "${SHADER}"
 DEPENDS "${SHADER}" VERBATIM)
add_custom_command(OUTPUT "${GEN}/sharp_copy_60.h"
 COMMAND "${DXC_EXECUTABLE}" -T cs_6_6 -E main -O3 -D SHARPEN_ONLY=1 -D CUSTOM_SHARPEN=60 -Fh "${GEN}/sharp_copy_60.h" -Vn sharp_copy_60 "${SHADER}"
 DEPENDS "${SHADER}" VERBATIM)
add_custom_command(OUTPUT "${GEN}/sharp_copy_70.h"
 COMMAND "${DXC_EXECUTABLE}" -T cs_6_6 -E main -O3 -D SHARPEN_ONLY=1 -D CUSTOM_SHARPEN=70 -Fh "${GEN}/sharp_copy_70.h" -Vn sharp_copy_70 "${SHADER}"
 DEPENDS "${SHADER}" VERBATIM)
add_custom_command(OUTPUT "${GEN}/sharp_copy_80.h"
 COMMAND "${DXC_EXECUTABLE}" -T cs_6_6 -E main -O3 -D SHARPEN_ONLY=1 -D CUSTOM_SHARPEN=80 -Fh "${GEN}/sharp_copy_80.h" -Vn sharp_copy_80 "${SHADER}"
 DEPENDS "${SHADER}" VERBATIM)
add_custom_command(OUTPUT "${GEN}/sharp_copy_90.h"
 COMMAND "${DXC_EXECUTABLE}" -T cs_6_6 -E main -O3 -D SHARPEN_ONLY=1 -D CUSTOM_SHARPEN=90 -Fh "${GEN}/sharp_copy_90.h" -Vn sharp_copy_90 "${SHADER}"
 DEPENDS "${SHADER}" VERBATIM)
add_custom_command(OUTPUT "${GEN}/sharp_copy_100.h"
 COMMAND "${DXC_EXECUTABLE}" -T cs_6_6 -E main -O3 -D SHARPEN_ONLY=1 -D CUSTOM_SHARPEN=100 -Fh "${GEN}/sharp_copy_100.h" -Vn sharp_copy_100 "${SHADER}"
 DEPENDS "${SHADER}" VERBATIM)
set(MB_HEADERS)
foreach(shutter IN ITEMS 0 25 50 75 100 150 200)
  set(header "${GEN}/mb_${shutter}.h")
  add_custom_command(OUTPUT "${header}"
    COMMAND "${DXC_EXECUTABLE}" -T ps_6_6 -E main -O3 -D SHUTTER=${shutter} -Fh "${header}" -Vn "mb_${shutter}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl" VERBATIM)
  list(APPEND MB_HEADERS "${header}")
endforeach()
add_custom_command(OUTPUT "${GEN}/mb_thin_0.h"
 COMMAND "${DXC_EXECUTABLE}" -T ps_6_6 -E main -O3 -D SHUTTER=0 -D THIN_DETAIL=1 -Fh "${GEN}/mb_thin_0.h" -Vn "mb_thin_0" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl" VERBATIM)
list(APPEND MB_HEADERS "${GEN}/mb_thin_0.h")
add_custom_command(OUTPUT "${GEN}/mb_thin_25.h"
 COMMAND "${DXC_EXECUTABLE}" -T ps_6_6 -E main -O3 -D SHUTTER=25 -D THIN_DETAIL=1 -Fh "${GEN}/mb_thin_25.h" -Vn "mb_thin_25" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl" VERBATIM)
list(APPEND MB_HEADERS "${GEN}/mb_thin_25.h")
add_custom_command(OUTPUT "${GEN}/mb_thin_50.h"
 COMMAND "${DXC_EXECUTABLE}" -T ps_6_6 -E main -O3 -D SHUTTER=50 -D THIN_DETAIL=1 -Fh "${GEN}/mb_thin_50.h" -Vn "mb_thin_50" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl" VERBATIM)
list(APPEND MB_HEADERS "${GEN}/mb_thin_50.h")
add_custom_command(OUTPUT "${GEN}/mb_thin_75.h"
 COMMAND "${DXC_EXECUTABLE}" -T ps_6_6 -E main -O3 -D SHUTTER=75 -D THIN_DETAIL=1 -Fh "${GEN}/mb_thin_75.h" -Vn "mb_thin_75" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl" VERBATIM)
list(APPEND MB_HEADERS "${GEN}/mb_thin_75.h")
add_custom_command(OUTPUT "${GEN}/mb_thin_100.h"
 COMMAND "${DXC_EXECUTABLE}" -T ps_6_6 -E main -O3 -D SHUTTER=100 -D THIN_DETAIL=1 -Fh "${GEN}/mb_thin_100.h" -Vn "mb_thin_100" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl" VERBATIM)
list(APPEND MB_HEADERS "${GEN}/mb_thin_100.h")
add_custom_command(OUTPUT "${GEN}/mb_thin_150.h"
 COMMAND "${DXC_EXECUTABLE}" -T ps_6_6 -E main -O3 -D SHUTTER=150 -D THIN_DETAIL=1 -Fh "${GEN}/mb_thin_150.h" -Vn "mb_thin_150" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl" VERBATIM)
list(APPEND MB_HEADERS "${GEN}/mb_thin_150.h")
add_custom_command(OUTPUT "${GEN}/mb_thin_200.h"
 COMMAND "${DXC_EXECUTABLE}" -T ps_6_6 -E main -O3 -D SHUTTER=200 -D THIN_DETAIL=1 -Fh "${GEN}/mb_thin_200.h" -Vn "mb_thin_200" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl" VERBATIM)
list(APPEND MB_HEADERS "${GEN}/mb_thin_200.h")
add_custom_command(OUTPUT "${GEN}/mb_strong_0.h"
 COMMAND "${DXC_EXECUTABLE}" -T ps_6_6 -E main -O3 -D SHUTTER=0 -D THIN_DETAIL=2 -Fh "${GEN}/mb_strong_0.h" -Vn "mb_strong_0" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl" VERBATIM)
list(APPEND MB_HEADERS "${GEN}/mb_strong_0.h")
add_custom_command(OUTPUT "${GEN}/mb_strong_25.h"
 COMMAND "${DXC_EXECUTABLE}" -T ps_6_6 -E main -O3 -D SHUTTER=25 -D THIN_DETAIL=2 -Fh "${GEN}/mb_strong_25.h" -Vn "mb_strong_25" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl" VERBATIM)
list(APPEND MB_HEADERS "${GEN}/mb_strong_25.h")
add_custom_command(OUTPUT "${GEN}/mb_strong_50.h"
 COMMAND "${DXC_EXECUTABLE}" -T ps_6_6 -E main -O3 -D SHUTTER=50 -D THIN_DETAIL=2 -Fh "${GEN}/mb_strong_50.h" -Vn "mb_strong_50" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl" VERBATIM)
list(APPEND MB_HEADERS "${GEN}/mb_strong_50.h")
add_custom_command(OUTPUT "${GEN}/mb_strong_75.h"
 COMMAND "${DXC_EXECUTABLE}" -T ps_6_6 -E main -O3 -D SHUTTER=75 -D THIN_DETAIL=2 -Fh "${GEN}/mb_strong_75.h" -Vn "mb_strong_75" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl" VERBATIM)
list(APPEND MB_HEADERS "${GEN}/mb_strong_75.h")
add_custom_command(OUTPUT "${GEN}/mb_strong_100.h"
 COMMAND "${DXC_EXECUTABLE}" -T ps_6_6 -E main -O3 -D SHUTTER=100 -D THIN_DETAIL=2 -Fh "${GEN}/mb_strong_100.h" -Vn "mb_strong_100" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl" VERBATIM)
list(APPEND MB_HEADERS "${GEN}/mb_strong_100.h")
add_custom_command(OUTPUT "${GEN}/mb_strong_150.h"
 COMMAND "${DXC_EXECUTABLE}" -T ps_6_6 -E main -O3 -D SHUTTER=150 -D THIN_DETAIL=2 -Fh "${GEN}/mb_strong_150.h" -Vn "mb_strong_150" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl" VERBATIM)
list(APPEND MB_HEADERS "${GEN}/mb_strong_150.h")
add_custom_command(OUTPUT "${GEN}/mb_strong_200.h"
 COMMAND "${DXC_EXECUTABLE}" -T ps_6_6 -E main -O3 -D SHUTTER=200 -D THIN_DETAIL=2 -Fh "${GEN}/mb_strong_200.h" -Vn "mb_strong_200" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl"
 DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl" VERBATIM)
list(APPEND MB_HEADERS "${GEN}/mb_strong_200.h")
foreach(shutter IN ITEMS 0 25 50 75 100 150 200)
  set(header "${GEN}/mb_unfiltered_${shutter}.h")
  add_custom_command(OUTPUT "${header}"
    COMMAND "${DXC_EXECUTABLE}" -T ps_6_6 -E main -O3 -D SHUTTER=${shutter} -D THIN_DETAIL=3 -Fh "${header}" -Vn "mb_unfiltered_${shutter}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl" VERBATIM)
  list(APPEND MB_HEADERS "${header}")
endforeach()
foreach(shutter IN ITEMS 0 25 50 75 100 150 200)
  set(header "${GEN}/mb_car_${shutter}.h")
  add_custom_command(OUTPUT "${header}"
    COMMAND "${DXC_EXECUTABLE}" -T ps_6_6 -E main -O3 -D SHUTTER=${shutter} -D THIN_DETAIL=4 -Fh "${header}" -Vn "mb_car_${shutter}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl" VERBATIM)
  list(APPEND MB_HEADERS "${header}")
endforeach()
add_library(F125Enhanced SHARED "${GEN}/sharp_resize_10.h" "${GEN}/sharp_resize_20.h" "${GEN}/sharp_resize_30.h" "${GEN}/sharp_resize_40.h" "${GEN}/sharp_resize_50.h" "${GEN}/sharp_resize_60.h" "${GEN}/sharp_resize_70.h" "${GEN}/sharp_resize_80.h" "${GEN}/sharp_resize_90.h" "${GEN}/sharp_resize_100.h" "${GEN}/sharp_copy_10.h" "${GEN}/sharp_copy_20.h" "${GEN}/sharp_copy_30.h" "${GEN}/sharp_copy_40.h" "${GEN}/sharp_copy_50.h" "${GEN}/sharp_copy_60.h" "${GEN}/sharp_copy_70.h" "${GEN}/sharp_copy_80.h" "${GEN}/sharp_copy_90.h" "${GEN}/sharp_copy_100.h" ${MB_HEADERS} probe.cpp "${GEN}/cas_resize.h" "${GEN}/cas_copy.h")
target_include_directories(F125Enhanced PRIVATE "${RESHADE_INCLUDE}" "${RESHADE_INCLUDE}/../deps/imgui" "${GEN}")
target_compile_features(F125Enhanced PRIVATE cxx_std_17)
set_target_properties(F125Enhanced PROPERTIES PREFIX "" SUFFIX ".addon64")
