cmake_minimum_required(VERSION 3.22)
project(fixture C)
include(GNUInstallDirs)

add_library(fixture STATIC fixture.c)
target_include_directories(fixture PUBLIC
	$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
	$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
install(TARGETS fixture EXPORT fixtureTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(FILES fixture.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT fixtureTargets NAMESPACE fixture::
	DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/fixture FILE fixtureConfig.cmake)

# These files hold the install prefix, so the package function removes them.
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/fixture.pc" "prefix=${CMAKE_INSTALL_PREFIX}\n")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/fixture.pc" DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
install(FILES README DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/fixture)
install(FILES fixture.3 DESTINATION ${CMAKE_INSTALL_MANDIR}/man3)
