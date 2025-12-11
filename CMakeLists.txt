cmake_minimum_required(VERSION 3.20)
project(OrderEngine VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Dependencies
set(BOOST_ROOT "/opt/homebrew")
set(Boost_NO_SYSTEM_PATHS OFF)
set(Boost_NO_BOOST_CMAKE ON)
find_package(Boost REQUIRED COMPONENTS thread program_options)
find_package(OpenSSL REQUIRED)
find_package(fmt REQUIRED)
find_package(nlohmann_json REQUIRED)

# Include directories
include_directories(include)

# Source files
file(GLOB_RECURSE SOURCES "src/*.cpp")

# Executable
add_executable(order_engine ${SOURCES})

# Link libraries
target_link_libraries(order_engine PRIVATE
    Boost::thread
    Boost::program_options
    OpenSSL::SSL
    OpenSSL::Crypto
    fmt::fmt
    nlohmann_json::nlohmann_json
    pthread
)

# Compiler warnings
if(MSVC)
    target_compile_options(order_engine PRIVATE /W4)
else()
    target_compile_options(order_engine PRIVATE -Wall -Wextra -Wpedantic)
endif()

