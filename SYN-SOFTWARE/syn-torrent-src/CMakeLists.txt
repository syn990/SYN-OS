cmake_minimum_required(VERSION 3.16)
project(syn-torrent VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Network)
find_package(PkgConfig REQUIRED)
# libtorrent-rasterbar is the BitTorrent engine (src/Engine.h);
# libmaxminddb reads the GeoIP database (src/GeoIp.h); zlib unpacks the
# database when the app fetches one.
pkg_check_modules(LIBTORRENT REQUIRED IMPORTED_TARGET libtorrent-rasterbar)
pkg_check_modules(MAXMINDDB REQUIRED IMPORTED_TARGET libmaxminddb)
find_package(ZLIB REQUIRED)

add_executable(syn-torrent
  src/main.cpp
  src/Engine.cpp src/Engine.h
  src/GeoIp.cpp src/GeoIp.h
  src/World.cpp src/World.h
  src/Syn.cpp src/Syn.h
  src/Models.cpp src/Models.h
  src/PieceBar.cpp src/PieceBar.h
  src/MapView.cpp src/MapView.h
  src/MainWindow.cpp src/MainWindow.h
  resources/syn-torrent.qrc
)
target_compile_definitions(syn-torrent PRIVATE SYN_TORRENT_VERSION="${PROJECT_VERSION}")
target_compile_options(syn-torrent PRIVATE -Wall -Wextra)
target_link_libraries(syn-torrent PRIVATE Qt6::Widgets Qt6::Network
  PkgConfig::LIBTORRENT PkgConfig::MAXMINDDB ZLIB::ZLIB)

# --shot: a picture of the window from a script (src/main.cpp). Off in
# the package.
option(SYN_TORRENT_TEST "build the --shot test option" OFF)
if (SYN_TORRENT_TEST)
  target_compile_definitions(syn-torrent PRIVATE SYN_TORRENT_TEST)
endif()

install(TARGETS syn-torrent RUNTIME DESTINATION bin)
install(FILES resources/syn-torrent.desktop DESTINATION share/applications)
install(FILES resources/syn-torrent.svg DESTINATION share/icons/hicolor/scalable/apps)
