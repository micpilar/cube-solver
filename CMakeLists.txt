cmake_minimum_required(VERSION 3.20)
project(cube_solver VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(CUBE_NATIVE_ARCH "Build with -march=native (local benchmarks only)" OFF)
option(CUBE_BUILD_TESTS "Build tests" ON)
option(CUBE_BUILD_CLI "Build the cube-solver CLI" ON)

add_library(cube_core STATIC
  src/core/cube.cpp
  src/core/moves.cpp
  src/solvers/kociemba.cpp
  src/solvers/algs.cpp
  src/solvers/methods.cpp
  src/solvers/bld.cpp
  src/solvers/pipeline.cpp
  src/solvers/report.cpp
  src/solvers/puzzle_session.cpp
  src/core/puzzle_registry.cpp
  src/sq1/sq1.cpp
  src/sq1/sq1_solver.cpp
  src/nxn/nxn.cpp
  src/nxn/nxn_model.cpp
  src/solvers/cube2_solver.cpp
  src/solvers/nxn_solver.cpp
  src/generated/algs_data.cpp
  src/generated/zz_f2l_data.cpp
)
target_include_directories(cube_core PUBLIC include)
target_compile_options(cube_core PRIVATE -Wall -Wextra -Wpedantic)
if(CUBE_NATIVE_ARCH)
  target_compile_options(cube_core PUBLIC -march=native)
endif()
find_package(Threads REQUIRED)
target_link_libraries(cube_core PUBLIC Threads::Threads)

if(CUBE_BUILD_CLI)
  add_executable(cube-solver src/cli/main.cpp)
  target_link_libraries(cube-solver PRIVATE cube_core)
  target_compile_options(cube-solver PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(CUBE_BUILD_TESTS)
  enable_testing()
  add_executable(cube_tests tests/test_core.cpp)
  target_link_libraries(cube_tests PRIVATE cube_core)
  target_compile_options(cube_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME cube_tests COMMAND cube_tests)

  add_executable(kociemba_tests tests/test_kociemba.cpp)
  target_link_libraries(kociemba_tests PRIVATE cube_core)
  target_compile_options(kociemba_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME kociemba_tests COMMAND kociemba_tests)

  add_executable(alg_tests tests/test_algs.cpp)
  target_link_libraries(alg_tests PRIVATE cube_core)
  target_compile_options(alg_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME alg_tests COMMAND alg_tests)

  add_executable(bld_tests tests/test_bld.cpp)
  target_link_libraries(bld_tests PRIVATE cube_core)
  target_compile_options(bld_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME bld_tests COMMAND bld_tests)

  # Randomized end-to-end soak test; intentionally not registered with CTest.
  add_executable(soak_tests tests/test_soak.cpp)
  target_link_libraries(soak_tests PRIVATE cube_core)
  target_compile_options(soak_tests PRIVATE -Wall -Wextra -Wpedantic)

  add_executable(pipeline_tests tests/test_pipeline.cpp)
  target_link_libraries(pipeline_tests PRIVATE cube_core)
  target_compile_options(pipeline_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME pipeline_tests COMMAND pipeline_tests)
  add_executable(puzzle_tests tests/test_puzzle.cpp)
  target_link_libraries(puzzle_tests PRIVATE cube_core)
  target_compile_options(puzzle_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME puzzle_tests COMMAND puzzle_tests)

  add_executable(nxn_tests tests/test_nxn.cpp)
  target_link_libraries(nxn_tests PRIVATE cube_core)
  target_compile_options(nxn_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME nxn_tests COMMAND nxn_tests)

  add_executable(cube_family_tests tests/test_cube_family.cpp)
  target_link_libraries(cube_family_tests PRIVATE cube_core)
  target_compile_options(cube_family_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME cube_family_tests COMMAND cube_family_tests)

  # Deterministic cube-family soak runner; intentionally not registered with CTest.
  add_executable(cube_soak_tests tests/test_cube_soak.cpp)
  target_link_libraries(cube_soak_tests PRIVATE cube_core)
  target_compile_options(cube_soak_tests PRIVATE -Wall -Wextra -Wpedantic)

  add_executable(sq1_tests tests/test_sq1.cpp)
  target_link_libraries(sq1_tests PRIVATE cube_core)
  target_compile_options(sq1_tests PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME sq1_tests COMMAND sq1_tests)

  if(CUBE_BUILD_CLI)
    add_test(NAME cli_tests COMMAND bash ${CMAKE_SOURCE_DIR}/tests/test_cli.sh $<TARGET_FILE:cube-solver>)
  endif()
endif()

option(CUBE_BUILD_BENCH "Build the native benchmark helper" ON)
if(CUBE_BUILD_BENCH)
  add_executable(bench_native bench/bench_native.cpp)
  target_link_libraries(bench_native PRIVATE cube_core)
  target_compile_options(bench_native PRIVATE -Wall -Wextra -Wpedantic)

  add_executable(bench_cube_family bench/bench_cube_family.cpp)
  target_link_libraries(bench_cube_family PRIVATE cube_core)
  target_compile_options(bench_cube_family PRIVATE -Wall -Wextra -Wpedantic)
endif()

option(CUBE_BUILD_WASM "Build the WebAssembly module with Emscripten" OFF)
if(CUBE_BUILD_WASM)
  add_custom_target(cube_wasm
    COMMAND ${CMAKE_COMMAND} -E env bash ${CMAKE_SOURCE_DIR}/tools/build_wasm.sh ${CMAKE_SOURCE_DIR}/web/public/wasm
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    COMMENT "Building WebAssembly bridge with Emscripten")
endif()
