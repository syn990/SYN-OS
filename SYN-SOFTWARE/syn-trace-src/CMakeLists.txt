cmake_minimum_required(VERSION 3.16)
project(syn-trace VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Network)
find_package(PkgConfig REQUIRED)
# libmaxminddb reads the GeoIP databases (src/GeoIp.h); zlib unpacks one
# when the app fetches it. The connections and the probes are the
# kernel's own interfaces (src/Conns.h, src/Tracer.h): no library.
pkg_check_modules(MAXMINDDB REQUIRED IMPORTED_TARGET libmaxminddb)
find_package(ZLIB REQUIRED)

add_executable(syn-trace
  src/main.cpp
  src/Conns.cpp src/Conns.h
  src/Tracer.cpp src/Tracer.h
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
target_compile_definitions(syn-trace PRIVATE SYN_TRACE_VERSION="${PROJECT_VERSION}")
target_compile_options(syn-trace PRIVATE -Wall -Wextra)
target_link_libraries(syn-trace PRIVATE Qt6::Widgets Qt6::Network PkgConfig::MAXMINDDB ZLIB::ZLIB)

# --shot: a picture of the window from a script (src/main.cpp). Off in
# the package.
option(SYN_TRACE_TEST "build the --shot test option" OFF)
if (SYN_TRACE_TEST)
  target_compile_definitions(syn-trace PRIVATE SYN_TRACE_TEST)
endif()

install(TARGETS syn-trace RUNTIME DESTINATION bin)
install(FILES resources/syn-trace.desktop DESTINATION share/applications)
install(FILES resources/syn-trace.svg DESTINATION share/icons/hicolor/scalable/apps)
