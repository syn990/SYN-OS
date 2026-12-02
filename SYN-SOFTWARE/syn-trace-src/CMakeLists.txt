cmake_minimum_required(VERSION 3.16)
project(syn-trace VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Network)
# libmaxminddb reads the GeoIP databases (src/GeoIp.h); zlib unpacks one
# when the app fetches it. The connections and the probes are the
# system's own interfaces (src/Conns.h, src/Tracer.h): no library.
if (WIN32)
  # Found directly: MSYS2's .pc files can hand over "/ucrt64/include",
  # which isn't a Windows path. Under the name pkg-config gives it.
  find_path(MAXMINDDB_INCLUDE_DIR maxminddb.h REQUIRED)
  find_library(MAXMINDDB_LIBRARY maxminddb REQUIRED)
  add_library(PkgConfig::MAXMINDDB UNKNOWN IMPORTED)
  set_target_properties(PkgConfig::MAXMINDDB PROPERTIES
    IMPORTED_LOCATION "${MAXMINDDB_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${MAXMINDDB_INCLUDE_DIR}")
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(MAXMINDDB REQUIRED IMPORTED_TARGET libmaxminddb)
endif()
find_package(ZLIB REQUIRED)

add_executable(syn-trace
  src/main.cpp
  src/Conns.h
  src/Tracer.h
  src/Engine.cpp src/Engine.h
  src/GeoIp.cpp src/GeoIp.h
  src/World.cpp src/World.h
  src/Syn.cpp src/Syn.h
  src/Models.cpp src/Models.h
  src/MapView.cpp src/MapView.h
  src/Sound.cpp src/Sound.h
  src/MainWindow.cpp src/MainWindow.h
  resources/syn-trace.qrc
)
# The connections and the probes are asked of Linux one way and of
# Windows another; everything else, and the small Windows parts inside it
# (#ifdef Q_OS_WIN), is one source.
if (WIN32)
  target_sources(syn-trace PRIVATE src/Conns_win.cpp src/Tracer_win.cpp resources/syn-trace.rc)
  set_target_properties(syn-trace PROPERTIES WIN32_EXECUTABLE ON)
  target_link_libraries(syn-trace PRIVATE iphlpapi ws2_32 winmm)
else()
  target_sources(syn-trace PRIVATE src/Conns.cpp src/Tracer.cpp)
endif()
target_compile_definitions(syn-trace PRIVATE SYN_TRACE_VERSION="${PROJECT_VERSION}")
target_compile_options(syn-trace PRIVATE -Wall -Wextra)
target_link_libraries(syn-trace PRIVATE Qt6::Widgets Qt6::Network PkgConfig::MAXMINDDB ZLIB::ZLIB)

# --shot: a picture of the window from a script (src/main.cpp). Off in
# the package.
option(SYN_TRACE_TEST "build the --shot test option" OFF)
if (SYN_TRACE_TEST)
  target_compile_definitions(syn-trace PRIVATE SYN_TRACE_TEST)
endif()

if (WIN32)
  # The libraries go beside it: build-windows.ps1 (or .sh) gathers them.
  install(TARGETS syn-trace RUNTIME DESTINATION .)
else()
  install(TARGETS syn-trace RUNTIME DESTINATION bin)
  install(FILES resources/syn-trace.desktop DESTINATION share/applications)
  install(FILES resources/syn-trace.svg DESTINATION share/icons/hicolor/scalable/apps)
endif()
