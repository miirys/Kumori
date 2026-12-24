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

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Network Qml Quick Svg WebSockets ShaderTools)
find_package(PkgConfig REQUIRED)
qt_standard_project_setup(REQUIRES 6.8)

add_compile_options(-Wall -Wextra)

# Mouse, cursor, keyboard and shortcuts for a running stream.
file(GLOB INPUT_SOURCES CONFIGURE_DEPENDS src/input/*.cpp src/input/*.h)
add_library(kumori_input STATIC ${INPUT_SOURCES} src/stream/InputLink.h)
target_include_directories(kumori_input PUBLIC src)
target_link_libraries(kumori_input PUBLIC Qt6::Core Qt6::Gui Qt6::Quick)

qt_add_executable(kumori src/main.cpp)
qt_add_qml_module(kumori URI Kumori VERSION 1.0 RESOURCE_PREFIX /qt/qml NO_PLUGIN QML_FILES qml/Main.qml)
target_link_libraries(kumori PRIVATE kumori_input Qt6::Quick Qt6::Qml)

install(TARGETS kumori RUNTIME DESTINATION bin)
