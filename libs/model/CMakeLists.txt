find_package(nlohmann_json CONFIG REQUIRED)

add_library(toss_model
  src/decimal.cpp
  src/datetime.cpp
  src/market_data.cpp
  src/account.cpp
  # market group
  src/price_limits.cpp
  src/candle.cpp
  src/stock.cpp
  src/market_info.cpp
  # account group
  src/holdings.cpp
  src/account_info.cpp
  # orders group
  src/order.cpp
  src/order_request.cpp
)
add_library(toss::model ALIAS toss_model)

target_include_directories(toss_model PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(toss_model PUBLIC nlohmann_json::nlohmann_json)
target_compile_features(toss_model PUBLIC cxx_std_23)

# Stable, version-independent export/install name for the .so/.a/.lib.
set_target_properties(toss_model PROPERTIES
  EXPORT_NAME model
  OUTPUT_NAME toss_model)

install(TARGETS toss_model
  EXPORT tossinvestTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
