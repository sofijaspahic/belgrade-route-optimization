cmake_minimum_required(VERSION 3.16)
project(crowdless_belgrade CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(WITH_VIEWER "Optional raylib live window (requires an internet download)" OFF)
option(WITH_RVO2 "Compare against the RVO2 library (install it first, see README)" ON)
option(ENABLE_OPENMP "Enable OpenMP in bundled RVO2" ON)

find_package(OpenMP REQUIRED)

# Bundled RVO2 is used by the multimodal intersection scenario and, when
# requested, by the existing ORCA-vs-RVO2 validation command.
add_subdirectory(third_party/RVO2 EXCLUDE_FROM_ALL)

# --- simulator core (shared by the command line, the tests and the viewer)
add_library(crowdless_core STATIC
  src/sim/yaml.cpp src/sim/orca.cpp src/sim/crowd.cpp src/sim/city.cpp src/sim/validation.cpp
  src/belgrade/belgrade_sim.cpp src/belgrade/attraction_matrix.cpp)
target_include_directories(crowdless_core PUBLIC src/sim src/belgrade)
if(MSVC)
  target_compile_options(crowdless_core PRIVATE /W4)
else()
  target_compile_options(crowdless_core PRIVATE -Wall -Wextra)
endif()
target_link_libraries(crowdless_core PUBLIC OpenMP::OpenMP_CXX)

if(WITH_RVO2)
  target_compile_definitions(crowdless_core PUBLIC WITH_RVO2)
  target_link_libraries(crowdless_core PUBLIC RVO::RVO)
  message(STATUS "Bundled RVO2 enabled: validation compares our ORCA with RVO2")
endif()

add_library(smart_intersection_core STATIC src/intersection/simulation.cpp)
target_include_directories(smart_intersection_core PUBLIC src/intersection)
target_link_libraries(smart_intersection_core PUBLIC RVO::RVO)

add_executable(crowdless src/sim/main.cpp)
target_link_libraries(crowdless PRIVATE crowdless_core smart_intersection_core)

enable_testing()
add_executable(crowdless_tests tests/tests.cpp)
target_link_libraries(crowdless_tests PRIVATE crowdless_core)
add_test(NAME all COMMAND crowdless_tests WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})

# Small deterministic probe used by the comprehensive validation runner.  It
# exercises the production BelgradeNetwork implementation without duplicating
# its routing algorithm in the test harness.
add_executable(route_probe tests/route_probe.cpp)
target_link_libraries(route_probe PRIVATE crowdless_core)

add_executable(intersection_tests tests/test_intersection.cpp)
target_link_libraries(intersection_tests PRIVATE smart_intersection_core)
foreach(scenario mixed turns vulnerable signals completion)
  add_test(NAME intersection_${scenario} COMMAND intersection_tests ${scenario})
endforeach()
add_test(
  NAME intersection_real_map_data
  COMMAND ${CMAKE_COMMAND}
    -DPROJECT_ROOT=${CMAKE_SOURCE_DIR}
    -P ${CMAKE_SOURCE_DIR}/tests/validate_intersection_map.cmake)
add_test(
  NAME belgrade_full_map_data
  COMMAND ${CMAKE_COMMAND}
    -DPROJECT_ROOT=${CMAKE_SOURCE_DIR}
    -P ${CMAKE_SOURCE_DIR}/tests/validate_belgrade_map.cmake)
add_test(
  NAME belgrade_smoke
  COMMAND crowdless belgrade ${CMAKE_SOURCE_DIR}/configs/belgrade_smoke.yaml
    --root ${CMAKE_SOURCE_DIR} --threads 4)
set_tests_properties(belgrade_smoke PROPERTIES TIMEOUT 60)

# A source checkout does not include the large local OSM datasets. A partial
# dataset still runs its checks and fails if files are missing or damaged.
if(NOT IS_DIRECTORY "${CMAKE_SOURCE_DIR}/data/belgrade")
  message(STATUS "No local Belgrade map: disabling two map tests")
  set_tests_properties(belgrade_full_map_data belgrade_smoke PROPERTIES DISABLED TRUE)
endif()
if(NOT IS_DIRECTORY "${CMAKE_SOURCE_DIR}/data/palata_nauke")
  message(STATUS "No local intersection map: disabling one map test")
  set_tests_properties(intersection_real_map_data PROPERTIES DISABLED TRUE)
endif()

if(WITH_VIEWER)
  include(FetchContent)
  set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(BUILD_GAMES OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(raylib
    GIT_REPOSITORY https://github.com/raysan5/raylib.git
    GIT_TAG 5.5
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(raylib)
  add_executable(crowdless_viewer src/viewer/viewer.cpp src/viewer/basemap.cpp)
  target_link_libraries(crowdless_viewer PRIVATE crowdless_core raylib)
  # fonts (Fira Sans, OFL) are read from the source tree at run time
  target_compile_definitions(crowdless_viewer PRIVATE CROWDLESS_ASSETS_DIR="${CMAKE_SOURCE_DIR}/assets")
endif()

add_library(advanced_mc STATIC
  src/hpc/risk_metrics.cpp src/hpc/stochastic_objective.cpp src/hpc/variance_reduction.cpp)
target_include_directories(advanced_mc PUBLIC src/hpc)
add_executable(test_advanced_mc tests/test_advanced_mc.cpp)
target_link_libraries(test_advanced_mc PRIVATE advanced_mc)
add_test(NAME advanced_mc COMMAND test_advanced_mc)
add_executable(monte_carlo_demo src/hpc/monte_carlo_demo.cpp)
target_link_libraries(monte_carlo_demo PRIVATE advanced_mc crowdless_core)

add_library(route_optimizer STATIC src/hpc/tsp.cpp src/hpc/optimizer.cpp)
target_include_directories(route_optimizer PUBLIC src/hpc)
target_link_libraries(route_optimizer PUBLIC advanced_mc)
add_executable(test_optimizer tests/test_optimizer.cpp)
target_link_libraries(test_optimizer PRIVATE route_optimizer)
add_test(NAME route_optimizer COMMAND test_optimizer)
add_executable(optimize_route src/hpc/optimize_route.cpp)
target_link_libraries(optimize_route PRIVATE route_optimizer crowdless_core)

add_library(mc_scenarios STATIC src/hpc/reference/scenario_generator.cpp src/hpc/reference/statistics.cpp
  src/hpc/reference/parallel_runner.cpp src/hpc/reference/monte_carlo.cpp src/hpc/travel_forecast.cpp)
target_include_directories(mc_scenarios BEFORE PUBLIC src/hpc/reference)
target_link_libraries(mc_scenarios PUBLIC route_optimizer crowdless_core)
add_executable(test_reference tests/test_reference.cpp)
target_link_libraries(test_reference PRIVATE mc_scenarios)
add_test(NAME reference COMMAND test_reference)
add_executable(main_hpc src/hpc/reference/main_hpc.cpp)
target_link_libraries(main_hpc PRIVATE mc_scenarios)
target_link_libraries(test_advanced_mc PRIVATE mc_scenarios)
add_executable(study src/hpc/reference/study.cpp)
target_link_libraries(study PRIVATE mc_scenarios)
add_executable(test_study tests/test_study.cpp)
target_link_libraries(test_study PRIVATE mc_scenarios)
add_test(NAME study COMMAND test_study)


add_library(monte_carlo STATIC
  src/hpc/adaptive_sampling.cpp
  src/hpc/stratified.cpp
  src/hpc/scenario_generator.cpp src/hpc/statistics.cpp
  src/hpc/parallel_runner.cpp src/hpc/monte_carlo.cpp)
target_link_libraries(monte_carlo PUBLIC route_optimizer crowdless_core)
add_executable(run_monte_carlo src/hpc/run_monte_carlo.cpp)
target_link_libraries(run_monte_carlo PRIVATE monte_carlo)
add_executable(test_monte_carlo tests/test_monte_carlo.cpp)
target_link_libraries(test_monte_carlo PRIVATE monte_carlo)
add_test(NAME monte_carlo COMMAND test_monte_carlo WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
add_executable(paired_mc src/hpc/paired_mc.cpp)
target_link_libraries(paired_mc PRIVATE monte_carlo)
add_executable(compare_mc src/hpc/compare_mc.cpp)
add_executable(profile_hpc src/hpc/profile_hpc.cpp)
target_link_libraries(profile_hpc PRIVATE monte_carlo)
add_test(NAME hpc_profiles COMMAND ${CMAKE_COMMAND}
  "-DRUNNER=$<TARGET_FILE:profile_hpc>" "-DSOURCE=${CMAKE_SOURCE_DIR}"
  -P "${CMAKE_SOURCE_DIR}/tests/hpc_profiles.cmake")
target_compile_definitions(profile_hpc PRIVATE HPC_BUILD_TYPE="$<CONFIG>" HPC_COMPILER="${CMAKE_CXX_COMPILER_ID}-${CMAKE_CXX_COMPILER_VERSION}")
target_link_libraries(compare_mc PRIVATE monte_carlo)
add_executable(adaptive_mc src/hpc/adaptive_mc.cpp)
target_link_libraries(adaptive_mc PRIVATE monte_carlo)
add_executable(test_adaptive_sampling tests/test_adaptive_sampling.cpp)
target_link_libraries(test_adaptive_sampling PRIVATE monte_carlo)
add_test(NAME adaptive_statistics COMMAND test_adaptive_sampling)
add_test(NAME adaptive_threads COMMAND ${CMAKE_COMMAND}
  "-DRUNNER=$<TARGET_FILE:adaptive_mc>" "-DSOURCE=${CMAKE_SOURCE_DIR}"
  -P "${CMAKE_SOURCE_DIR}/tests/adaptive_threads.cmake")
add_executable(test_stratified tests/test_stratified.cpp)
target_link_libraries(test_stratified PRIVATE monte_carlo)
add_test(NAME stratified_statistics COMMAND test_stratified)
add_test(NAME stratified_threads COMMAND ${CMAKE_COMMAND}
  "-DRUNNER=$<TARGET_FILE:compare_mc>" "-DSOURCE=${CMAKE_SOURCE_DIR}"
  -P "${CMAKE_SOURCE_DIR}/tests/stratified_threads.cmake")

add_test(NAME integrated_route
  COMMAND ${CMAKE_COMMAND}
    "-DRUNNER=$<TARGET_FILE:run_monte_carlo>"
    "-DOPTIMIZER=$<TARGET_FILE:optimize_route>"
    "-DSOURCE=${CMAKE_SOURCE_DIR}"
    -P "${CMAKE_SOURCE_DIR}/tests/integrated_route.cmake")
