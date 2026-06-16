add_library(toss_state
  src/view.cpp
  src/projected_state.cpp
  src/state_handle.cpp
)
add_library(toss::state ALIAS toss_state)

target_include_directories(toss_state PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(toss_state
  PUBLIC toss::model
         toss::client)
target_compile_features(toss_state PUBLIC cxx_std_23)

# Stable, version-independent export/install name for the .so/.a/.lib.
set_target_properties(toss_state PROPERTIES
  EXPORT_NAME state
  OUTPUT_NAME toss_state)

install(TARGETS toss_state
  EXPORT tossinvestTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
