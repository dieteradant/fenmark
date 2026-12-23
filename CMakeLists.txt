cmake_minimum_required(VERSION 3.20)
project(fenmark LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_library(fensim STATIC
  src/sim/defs.cpp src/sim/world.cpp src/sim/path.cpp src/sim/mapgen.cpp src/sim/ai.cpp src/sim/save.cpp
  src/sim/mission.cpp)
target_include_directories(fensim PUBLIC src)
# No fused multiply-add, so that different processors compute the same match.
target_compile_options(fensim PRIVATE -Wall -Wextra -ffp-contract=off)

add_library(fennet STATIC src/net/link.cpp src/net/session.cpp)
target_link_libraries(fennet PUBLIC fensim)
target_compile_options(fennet PRIVATE -Wall -Wextra)

add_executable(fentests tests/sim_tests.cpp)
target_link_libraries(fentests PRIVATE fensim)
add_executable(fennettests tests/net_tests.cpp)
target_link_libraries(fennettests PRIVATE fennet)
enable_testing()
# One entry per test so `ctest -j` runs them side by side.
foreach(t gathering training farming walls counters rams barter tide reachable deterministic
          saving damaged_saves
          chapter_saves
          hills high_ground building_on_hills flat_saves
          matches31 matches35 matches39 matches43)
  add_test(NAME ${t} COMMAND fentests ${t})
endforeach()
foreach(c RANGE 1 6)
  foreach(s gentle steady fierce)
    add_test(NAME chapter${c}_${s} COMMAND fentests chapter${c}_${s})
  endforeach()
endforeach()
foreach(t lockstep orders dropout drift strangers refusals hostile)
  add_test(NAME net_${t} COMMAND fennettests ${t})
endforeach()

find_package(SDL3 REQUIRED CONFIG)
add_executable(fenmark
  src/app/main.cpp src/app/game.cpp src/app/canvas.cpp src/app/text.cpp
  src/app/art.cpp src/app/hud.cpp src/app/audio.cpp src/app/saves.cpp src/app/online.cpp
  src/app/campaign.cpp)
target_link_libraries(fenmark PRIVATE fennet SDL3::SDL3)
target_compile_options(fenmark PRIVATE -Wall -Wextra)
if(APPLE)
  target_link_libraries(fenmark PRIVATE "-framework CoreText" "-framework CoreGraphics" "-framework CoreFoundation")
endif()
