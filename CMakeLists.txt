cmake_minimum_required(VERSION 3.21)
project(whirl LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Sql Test)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB whirl_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM whirl_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(whirl_core STATIC ${whirl_sources})
target_include_directories(whirl_core PUBLIC src)
target_link_libraries(whirl_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus Qt6::Sql)
target_compile_options(whirl_core PUBLIC -Wall -Wextra)

add_executable(whirl src/main.cpp src/resources.qrc)
target_link_libraries(whirl PRIVATE whirl_core)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(whirl_tests tests/whirl_tests.cpp src/resources.qrc)
target_link_libraries(whirl_tests PRIVATE whirl_core Qt6::Test)
add_test(NAME whirl_tests COMMAND whirl_tests)
set_tests_properties(whirl_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS whirl RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/whirl.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/whirl.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/whirl)
