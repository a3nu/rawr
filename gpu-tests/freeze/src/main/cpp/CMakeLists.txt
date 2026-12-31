cmake_minimum_required(VERSION 3.22)
project(rawr_freeze_bench LANGUAGES CXX)
get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../.." ABSOLUTE)
set(MFSR "${ROOT}/native/multiframe/merge_mfsr")
set(APP "${ROOT}/app/src/main/cpp")
add_library(rawr_freeze_bench SHARED
    bench_jni.cpp
    "${ROOT}/tools/frame_sr/bench/FreezeBench.cpp"
    "${APP}/capture/multiframe/frame_sr/FrameSr.cpp"
    "${MFSR}/Freeze.cpp"
    "${MFSR}/Reference.cpp"
    "${MFSR}/Alignment.cpp"
    "${MFSR}/Coverage.cpp")
file(GLOB INCLUDES "${ROOT}/native/*/include")
target_include_directories(rawr_freeze_bench PRIVATE "${APP}" "${MFSR}" "${ROOT}/tools/frame_sr/bench" ${INCLUDES})
target_compile_features(rawr_freeze_bench PRIVATE cxx_std_20)
target_compile_definitions(rawr_freeze_bench PRIVATE FRAME_SR_GLES)
target_compile_options(rawr_freeze_bench PRIVATE -O3 -Wall)
target_link_libraries(rawr_freeze_bench PRIVATE EGL GLESv3 log)
