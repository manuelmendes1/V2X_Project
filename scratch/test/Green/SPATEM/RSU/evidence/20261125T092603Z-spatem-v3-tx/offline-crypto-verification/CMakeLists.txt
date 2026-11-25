cmake_minimum_required(VERSION 3.20)
project(spatem_v3_offline_verify LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(REPO_PATH "" CACHE PATH "ns-3 worktree")

find_package(Vanetza CONFIG REQUIRED)

add_executable(spatem_v3_offline_verify
    src/main.cc
    "${REPO_PATH}/scratch/vanetza_integration/context/its_time/its_start_time_parser.cc"
)

target_include_directories(spatem_v3_offline_verify PRIVATE
    "${REPO_PATH}/scratch"
)

target_link_libraries(spatem_v3_offline_verify PRIVATE
    Vanetza::vanetza
)
