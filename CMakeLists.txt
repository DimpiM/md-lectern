cmake_minimum_required(VERSION 3.21)
project(md-quill LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Test)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB md-quill_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM md-quill_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(md-quill_core STATIC ${md-quill_sources})
target_include_directories(md-quill_core PUBLIC src)
target_link_libraries(md-quill_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus)
target_compile_options(md-quill_core PUBLIC -Wall -Wextra)

# --- ansicht: the reader view (block model, background loading, tests) ---
find_package(Qt6 REQUIRED COMPONENTS Concurrent)
target_link_libraries(md-quill_core PUBLIC Qt6::Concurrent)
add_executable(ansicht_tests tests/ansicht_tests.cpp src/resources.qrc)
target_link_libraries(ansicht_tests PRIVATE md-quill_core Qt6::Test)
add_test(NAME ansicht_tests COMMAND ansicht_tests)
set_tests_properties(ansicht_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
# --- end ansicht ---

add_executable(md-quill src/main.cpp src/resources.qrc)
target_link_libraries(md-quill PRIVATE md-quill_core)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(md-quill_tests tests/md-quill_tests.cpp src/resources.qrc)
target_link_libraries(md-quill_tests PRIVATE md-quill_core Qt6::Test)
add_test(NAME md-quill_tests COMMAND md-quill_tests)
set_tests_properties(md-quill_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS md-quill RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/md-quill.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/md-quill.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/md-quill)
