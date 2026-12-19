cmake_minimum_required(VERSION 3.16)
project(TaichungAdaptiveTravel VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include_directories(include)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS "src/*.cpp")

include(FetchContent)
FetchContent_Declare(
json 
URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
)
FetchContent_MakeAvailable(json)

FetchContent_Declare(
  httplib
  GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
  GIT_TAG v0.20.1
)
FetchContent_MakeAvailable(httplib)

find_package(OpenSSL REQUIRED)

add_executable(TaichungAdaptiveTravel ${SOURCES})
target_link_libraries(TaichungAdaptiveTravel PRIVATE nlohmann_json::nlohmann_json httplib::httplib OpenSSL::SSL OpenSSL::Crypto)