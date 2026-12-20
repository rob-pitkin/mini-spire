cmake_minimum_required(VERSION 3.16)
project(minispire CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra -Wpedantic)

add_library(minispire
  src/action.cc
  src/combat_state.cc
  src/combat_env.cc
  src/combat_view.cc
  src/enemy.cc
  src/encounter.cc
  src/event.cc
  src/map.cc
  src/neow.cc
  src/run_loop.cc
  src/run_obs.cc
  src/run_view.cc
  src/run_env.cc
  src/potion.cc
  src/relic.cc
  src/query.cc
  src/run_state.cc
  src/turn_loop.cc
)

target_include_directories(minispire PUBLIC src)

# Position-independent code so this static lib can be linked into the
# pybind11 shared-object extension module (required on Linux; harmless on
# macOS/Windows).
set_target_properties(minispire PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Pybind11 extension module — only when scikit-build-core invokes us.
if(SKBUILD)
  find_package(pybind11 CONFIG REQUIRED)
  pybind11_add_module(_core bindings/_core.cc)
  target_link_libraries(_core PRIVATE minispire)
  # Install into the package directory inside the wheel.
  install(TARGETS _core LIBRARY DESTINATION minispire)
endif()

# Tests
option(MINISPIRE_BUILD_TESTS "Build unit tests" ON)
if(MINISPIRE_BUILD_TESTS AND NOT SKBUILD)
  include(FetchContent)
  FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG        v1.14.0
  )
  # Avoid GoogleTest installing itself / overriding parent project settings.
  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)

  enable_testing()

  add_executable(minispire_tests
    tests/test_helpers.cc
    tests/test_card.cc
    tests/test_colorless.cc
    tests/test_choice.cc
    tests/test_enemy.cc
    tests/test_combat_state.cc
    tests/test_turn_loop.cc
    tests/test_combat_env.cc
    tests/test_card_queue.cc
    tests/test_debuff_timing.cc
    tests/test_curse_effects.cc
    tests/test_thievery.cc
    tests/test_encounter.cc
    tests/test_events.cc
    tests/test_event_choices.cc
    tests/test_event_rewards.cc
    tests/test_event_fights.cc
    tests/test_match_and_keep.cc
    tests/test_mask_oracle.cc
    tests/test_map.cc
    tests/test_neow.cc
    tests/test_treasure_room.cc
    tests/test_run_loop.cc
    tests/test_relic_obs.cc
    tests/test_run_obs.cc
    tests/test_run_env.cc
    tests/test_layout.cc
    tests/test_bosses.cc
    tests/test_post_win.cc
    tests/test_pile_costs.cc
    tests/test_queued_cards.cc
    tests/test_mask_buffer.cc
    tests/test_run_view.cc
    tests/test_fight_view.cc
    tests/test_path_choice.cc
    tests/test_rest_site.cc
    tests/test_relic_potion.cc
    tests/test_potions.cc
    tests/test_relic_state.cc
    tests/test_relic_triggers.cc
    tests/test_shop.cc
    tests/test_run_rng.cc
    tests/test_run_state.cc
  )
  target_link_libraries(minispire_tests PRIVATE minispire GTest::gtest_main)
  target_include_directories(minispire_tests PRIVATE tests)

  include(GoogleTest)
  gtest_discover_tests(minispire_tests)
endif()

# Benchmarks (ROB-81). Not a test target: it is timing, so it must never gate
# CI on a shared runner's scheduling noise. Build explicitly with
#   cmake --build build --target minispire_bench
# and always from a Release build — Debug and ASan numbers differ by an order
# of magnitude and are not publishable.
if(NOT SKBUILD)
  add_executable(minispire_bench EXCLUDE_FROM_ALL benchmarks/bench_engine.cc)
  target_link_libraries(minispire_bench PRIVATE minispire)
endif()
