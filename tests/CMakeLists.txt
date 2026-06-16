find_package(Catch2 3 CONFIG REQUIRED)

add_executable(toss_tests
  test_decimal.cpp
  test_market_data.cpp
  test_fsm.cpp
)
target_link_libraries(toss_tests PRIVATE toss::model toss::state Catch2::Catch2WithMain)

include(Catch)
catch_discover_tests(toss_tests)
