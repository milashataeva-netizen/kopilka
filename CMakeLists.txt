cmake_minimum_required(VERSION 3.16)
project(kopilka CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Threads REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(SQLite3 REQUIRED)

add_executable(kopilka src/main.cpp)
target_compile_options(kopilka PRIVATE -Wall -Wextra)
target_link_libraries(kopilka PRIVATE Threads::Threads OpenSSL::Crypto SQLite::SQLite3)

if(WIN32)
  target_link_libraries(kopilka PRIVATE ws2_32)
  target_compile_definitions(kopilka PRIVATE _WIN32_WINNT=0x0A00)
endif()
