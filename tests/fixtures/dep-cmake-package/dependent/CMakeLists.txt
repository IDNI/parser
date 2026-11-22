cmake_minimum_required(VERSION 3.22)
project(dependent C)
include(GNUInstallDirs)

find_package(fixture CONFIG REQUIRED)
add_library(dependent STATIC dependent.c)
target_link_libraries(dependent PRIVATE fixture::fixture)
install(TARGETS dependent ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(FILES dependent.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
