cmake_minimum_required(VERSION 3.21)

# The version is written once, in the package's recipe.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS packaging/PKGBUILD)
file(STRINGS packaging/PKGBUILD md-quill_version REGEX "^pkgver=")
string(REPLACE "pkgver=" "" md-quill_version "${md-quill_version}")
project(md-quill VERSION ${md-quill_version} LANGUAGES CXX)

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

# Markdown is parsed by md4c, which ships a pkg-config file; KSyntaxHighlighting
# colors code blocks; loading and parsing run on Qt Concurrent's workers.
find_package(Qt6 REQUIRED COMPONENTS Concurrent)
find_package(KF6SyntaxHighlighting REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(MD4C REQUIRED IMPORTED_TARGET md4c)
target_link_libraries(md-quill_core PUBLIC Qt6::Concurrent KF6::SyntaxHighlighting)
target_link_libraries(md-quill_core PRIVATE PkgConfig::MD4C)

add_executable(md-quill src/main.cpp src/resources.qrc)
target_link_libraries(md-quill PRIVATE md-quill_core)
target_compile_definitions(md-quill PRIVATE MD_QUILL_VERSION="${PROJECT_VERSION}")

# Every test runs offscreen. The ones that load QML carry the resources.
enable_testing()
function(add_md_quill_test name)
  add_executable(${name} tests/${name}.cpp ${ARGN})
  target_link_libraries(${name} PRIVATE md-quill_core Qt6::Test)
  target_compile_definitions(${name} PRIVATE MDQUILL_TEST_DATA="${CMAKE_SOURCE_DIR}/tests/data")
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
endfunction()

add_test(NAME version COMMAND md-quill --version)
set_tests_properties(version PROPERTIES
  ENVIRONMENT QT_QPA_PLATFORM=offscreen PASS_REGULAR_EXPRESSION "^md-quill ${PROJECT_VERSION}\n$")
add_md_quill_test(md-quill_tests src/resources.qrc)
add_md_quill_test(ansicht_tests src/resources.qrc)
add_md_quill_test(integration_tests src/resources.qrc)
# The table of contents and the search, down to the keys in the real window.
add_md_quill_test(navigation_tests src/resources.qrc)
# The wheel, the touchpad and held keys, and the column as the window grows.
add_md_quill_test(scrolling_tests src/resources.qrc)
# Resizes, scrolls and reloads a large document hundreds of times and checks
# that the reader's memory stays flat.
add_md_quill_test(memory_tests src/resources.qrc)
# Loads a 5 MB document and checks that it is quick and never blocks the window.
add_md_quill_test(performance_tests src/resources.qrc)
add_md_quill_test(parser_tests)
add_md_quill_test(highlighter_tests)
# Images: resolving sources and loading web images, against a local HTTP server.
add_md_quill_test(images_tests)
add_md_quill_test(watcher_tests)
# Text from a document never runs as HTML, and odd files never hang the reader.
add_md_quill_test(safety_tests src/resources.qrc)
# The fake mmdc in tests/ covers caching, sharing, errors and the time limit.
add_md_quill_test(mermaid_tests)

# The real mmdc comes from npm, not from a package CI could install, so the
# test against it is registered only where it is found, and CMake says so.
find_program(MD_QUILL_MMDC mmdc HINTS $ENV{HOME}/.local/bin)
if(MD_QUILL_MMDC)
  add_test(NAME mermaid_real_mmdc COMMAND mermaid_tests realMmdcDrawsTheDiagram)
  set_tests_properties(mermaid_real_mmdc PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;MD_QUILL_REAL_MMDC=${MD_QUILL_MMDC}" TIMEOUT 90)
else()
  message(STATUS "mmdc not found: the test against the real Mermaid CLI is not registered")
endif()

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS md-quill RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/md-quill.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/md-quill.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/md-quill)
