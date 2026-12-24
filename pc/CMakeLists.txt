cmake_minimum_required(VERSION 3.25)
project(Kumori VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()
find_program(CCACHE ccache)
if(CCACHE)
    set(CMAKE_CXX_COMPILER_LAUNCHER ${CCACHE})
endif()

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Network Qml Quick Svg WebSockets ShaderTools Concurrent)
find_package(QCoro6 REQUIRED COMPONENTS Core Network)
find_package(Qt6Keychain REQUIRED)
qcoro_enable_coroutines()
find_package(PkgConfig REQUIRED)
find_package(SDL3 REQUIRED CONFIG)
find_package(LibDataChannel REQUIRED)
find_package(OpenSSL REQUIRED)
pkg_check_modules(MEDIA REQUIRED IMPORTED_TARGET libavcodec libavutil opus)
if(UNIX AND NOT APPLE)
    pkg_check_modules(LINUX_MEDIA REQUIRED IMPORTED_TARGET libva libva-drm libdrm egl gl ffnvcodec)
endif()
qt_standard_project_setup(REQUIRES 6.8)

add_compile_options(-Wall -Wextra -Wno-missing-field-initializers)

# Mouse, cursor, keyboard and shortcuts for a running stream.
file(GLOB INPUT_SOURCES CONFIGURE_DEPENDS src/input/*.cpp src/input/*.h)
add_library(kumori_input STATIC ${INPUT_SOURCES} src/stream/InputLink.h)
target_include_directories(kumori_input PUBLIC src)
target_link_libraries(kumori_input PUBLIC Qt6::Core Qt6::Gui Qt6::Quick)

# The account, the library, settings and the player's state.
file(GLOB CORE_SOURCES CONFIGURE_DEPENDS src/core/*.cpp src/core/*.h src/gfn/*.cpp src/gfn/*.h src/app/*.cpp src/app/*.h
    src/pads/*.cpp src/pads/*.h src/ui/*.cpp src/ui/*.h src/stream/*.cpp src/stream/*.h src/stream/media/*.cpp src/stream/media/*.h src/stream/webrtc/*.cpp src/stream/webrtc/*.h)

qt_add_executable(kumori src/main.cpp ${CORE_SOURCES})
target_include_directories(kumori PRIVATE src src/app src/core src/gfn src/stream src/stream/media src/pads src/ui)
qt_add_qml_module(kumori URI Kumori VERSION 1.0 RESOURCE_PREFIX /qt/qml NO_PLUGIN QML_FILES qml/Main.qml)
target_link_libraries(kumori PRIVATE kumori_input Qt6::Quick Qt6::Qml Qt6::Network Qt6::Concurrent
    Qt6::WebSockets QCoro::Core QCoro::Network qt6keychain
    SDL3::SDL3 LibDataChannel::LibDataChannel OpenSSL::Crypto PkgConfig::MEDIA)
if(TARGET PkgConfig::LINUX_MEDIA)
    target_link_libraries(kumori PRIVATE PkgConfig::LINUX_MEDIA)
endif()

install(TARGETS kumori RUNTIME DESTINATION bin)
