cmake_minimum_required(VERSION 3.24)
project(MQ3VideoBenchmark LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
file(TO_CMAKE_PATH "${MQ3_SOURCE_ROOT}" MQ3_SOURCE_ROOT)
add_library(mq3_runtime STATIC
  "${MQ3_SOURCE_ROOT}/src/native_loader.cpp"
  "${MQ3_SOURCE_ROOT}/src/native_runtime.cpp"
  "${MQ3_SOURCE_ROOT}/src/memory_operation.cpp"
  "${MQ3_SOURCE_ROOT}/src/guest_memory.cpp"
  "${MQ3_SOURCE_ROOT}/src/psr.cpp")
target_include_directories(mq3_runtime PUBLIC "${MQ3_SOURCE_ROOT}/include")
add_executable(video_benchmark video_benchmark.cpp)
target_link_libraries(video_benchmark PRIVATE mq3_runtime)
add_executable(sprite_benchmark sprite_benchmark.cpp)
target_link_libraries(sprite_benchmark PRIVATE mq3_runtime)
