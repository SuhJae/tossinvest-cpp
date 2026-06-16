find_package(cpr CONFIG REQUIRED)

add_library(toss_client
  src/credentials.cpp
  src/client.cpp
  src/client_market.cpp
  src/client_account.cpp
  src/client_orders.cpp
)
add_library(toss::client ALIAS toss_client)

target_include_directories(toss_client PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(toss_client
  PUBLIC  toss::model
  PRIVATE cpr::cpr)
target_compile_features(toss_client PUBLIC cxx_std_23)

# Stable, version-independent export/install name for the .so/.a/.lib.
set_target_properties(toss_client PROPERTIES
  EXPORT_NAME client
  OUTPUT_NAME toss_client)

install(TARGETS toss_client
  EXPORT tossinvestTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
