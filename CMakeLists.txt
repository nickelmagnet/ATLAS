cmake_minimum_required(VERSION 3.15)
project(atlas CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/bin")

find_package(unofficial-sqlite3 CONFIG REQUIRED)
find_package(CLI11 CONFIG REQUIRED)

include_directories("${CMAKE_CURRENT_SOURCE_DIR}/include")

add_executable(atlas
    src/main.cpp
    src/db.cpp
    src/cli.cpp
    src/task.cpp
    src/scorer.cpp
)
target_link_libraries(atlas PRIVATE
    unofficial::sqlite3::sqlite3
    CLI11::CLI11
)

add_executable(test_scorer
    src/scorer.cpp
    src/task.cpp
    tests/scorer_test.cpp
)
