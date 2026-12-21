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

# --- Markdown parser (md4c) ---
# md4c ships a pkg-config file; linking it into the core library reaches the
# app and every test through md-quill_core.
find_package(PkgConfig REQUIRED)
pkg_check_modules(MD4C REQUIRED IMPORTED_TARGET md4c)
target_link_libraries(md-quill_core PRIVATE PkgConfig::MD4C)
add_executable(parser_tests tests/parser_tests.cpp)
target_link_libraries(parser_tests PRIVATE md-quill_core Qt6::Test)
target_compile_definitions(parser_tests PRIVATE
  MDQUILL_TEST_DATA="${CMAKE_SOURCE_DIR}/tests/data")
add_test(NAME parser_tests COMMAND parser_tests)
set_tests_properties(parser_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# Code highlighting: KSyntaxHighlighting colors code blocks with the Omarchy palette.
find_package(KF6SyntaxHighlighting REQUIRED)
target_link_libraries(md-quill_core PUBLIC KF6::SyntaxHighlighting)
add_executable(highlighter_tests tests/highlighter_tests.cpp)
target_link_libraries(highlighter_tests PRIVATE md-quill_core Qt6::Test)
add_test(NAME highlighter_tests COMMAND highlighter_tests)
set_tests_properties(highlighter_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# Images: resolving image sources and loading web images on request, tested
# against a local HTTP server.
add_executable(images_tests tests/images_tests.cpp)
target_link_libraries(images_tests PRIVATE md-quill_core Qt6::Test)
add_test(NAME images_tests COMMAND images_tests)

# File watcher: reports changes to the open file.
add_executable(watcher_tests tests/watcher_tests.cpp)
target_link_libraries(watcher_tests PRIVATE md-quill_core Qt6::Test)
add_test(NAME watcher_tests COMMAND watcher_tests)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS md-quill RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/md-quill.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/md-quill.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/md-quill)

# --- Mermaid renderer tests ---------------------------------------------------
# The fake mmdc in tests/ covers caching, sharing, errors and the time limit.
# The real mmdc comes from npm, not from a package CI could install, so the
# test against it is registered only where it is found, and CMake says so.
add_executable(mermaid_tests tests/mermaid_tests.cpp)
target_link_libraries(mermaid_tests PRIVATE md-quill_core Qt6::Test)
add_test(NAME mermaid_tests COMMAND mermaid_tests)
set_tests_properties(mermaid_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
find_program(MD_QUILL_MMDC mmdc HINTS $ENV{HOME}/.local/bin)
if(MD_QUILL_MMDC)
  add_test(NAME mermaid_real_mmdc COMMAND mermaid_tests realMmdcDrawsTheDiagram)
  set_tests_properties(mermaid_real_mmdc PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;MD_QUILL_REAL_MMDC=${MD_QUILL_MMDC}" TIMEOUT 90)
else()
  message(STATUS "mmdc not found: the test against the real Mermaid CLI is not registered")
endif()
