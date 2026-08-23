cmake_minimum_required(VERSION 3.16)
project(LittleNewJson_Cpp)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(LittleNewJson liten_json.cpp main.cpp)

# JSONTestSuite runner (parsing / transform modes).
add_executable(LittleNewJson_Suite test_suite.cpp liten_json.cpp)
