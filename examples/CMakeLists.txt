# Live examples -- developer utilities, NOT part of the installed package. They
# read credentials from the environment via Credentials::from_env() and talk to
# the real Toss Securities API, so they are gated behind TOSSINVEST_BUILD_EXAMPLES
# and never built when tossinvest is consumed as a subproject.

add_executable(quickstart quickstart.cpp)
target_link_libraries(quickstart PRIVATE toss::client)

add_executable(reconciler reconciler.cpp)
target_link_libraries(reconciler PRIVATE toss::state)
