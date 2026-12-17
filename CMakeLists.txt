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
foreach(taps IN ITEMS 8 16)
  foreach(detail RANGE 0 4)
    foreach(shutter IN ITEMS 0 25 50 75 100 150 200)
      set(symbol "mb_q${taps}_d${detail}_s${shutter}")
      set(header "${GEN}/${symbol}.h")
      add_custom_command(OUTPUT "${header}"
        COMMAND "${DXC_EXECUTABLE}" -T ps_6_6 -E main -O3 -D SHUTTER=${shutter} -D THIN_DETAIL=${detail} -D BLUR_TAPS=${taps} -Fh "${header}" -Vn "${symbol}" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/vector_mb.hlsl" VERBATIM)
      list(APPEND MB_HEADERS "${header}")
    endforeach()
  endforeach()
endforeach()
add_library(F125Enhanced SHARED "${GEN}/sharp_resize_10.h" "${GEN}/sharp_resize_20.h" "${GEN}/sharp_resize_30.h" "${GEN}/sharp_resize_40.h" "${GEN}/sharp_resize_50.h" "${GEN}/sharp_resize_60.h" "${GEN}/sharp_resize_70.h" "${GEN}/sharp_resize_80.h" "${GEN}/sharp_resize_90.h" "${GEN}/sharp_resize_100.h" "${GEN}/sharp_copy_10.h" "${GEN}/sharp_copy_20.h" "${GEN}/sharp_copy_30.h" "${GEN}/sharp_copy_40.h" "${GEN}/sharp_copy_50.h" "${GEN}/sharp_copy_60.h" "${GEN}/sharp_copy_70.h" "${GEN}/sharp_copy_80.h" "${GEN}/sharp_copy_90.h" "${GEN}/sharp_copy_100.h" ${MB_HEADERS} probe.cpp "${GEN}/cas_resize.h" "${GEN}/cas_copy.h")
target_include_directories(F125Enhanced PRIVATE "${RESHADE_INCLUDE}" "${RESHADE_INCLUDE}/../deps/imgui" "${GEN}")
target_compile_features(F125Enhanced PRIVATE cxx_std_17)
set_target_properties(F125Enhanced PROPERTIES PREFIX "" SUFFIX ".addon64")
