cmake_minimum_required(VERSION 3.24)
project(BasketballGame VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_GAMES OFF CACHE BOOL "" FORCE)
FetchContent_Declare(raylib
  URL https://github.com/raysan5/raylib/archive/refs/tags/6.0.tar.gz
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(raylib)

add_executable(BasketballGame WIN32 src/main.cpp)
target_include_directories(BasketballGame PRIVATE src)
target_link_libraries(BasketballGame PRIVATE raylib)
if(MINGW)
  target_link_options(BasketballGame PRIVATE -static -static-libgcc -static-libstdc++)
endif()
if(EMSCRIPTEN)
  set_target_properties(BasketballGame PROPERTIES OUTPUT_NAME "index" SUFFIX ".html")
  target_link_options(BasketballGame PRIVATE
    -sASYNCIFY
    -sALLOW_MEMORY_GROWTH=1
    -sWASM=1
    "--shell-file=${CMAKE_CURRENT_SOURCE_DIR}/web/shell.html")
endif()

enable_testing()
add_executable(game_tests tests/test_game_math.cpp)
target_include_directories(game_tests PRIVATE src)
add_test(NAME game_math COMMAND game_tests)

install(TARGETS BasketballGame RUNTIME DESTINATION .)
