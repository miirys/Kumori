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
if(NOT WIN32) # Windows encrypts for the account by itself
    find_package(Qt6Keychain REQUIRED)
    set(KEYCHAIN qt6keychain)
endif()
qcoro_enable_coroutines()
find_package(PkgConfig REQUIRED)
find_package(SDL3 REQUIRED CONFIG)
find_package(LibDataChannel REQUIRED)
find_package(OpenSSL REQUIRED)
pkg_check_modules(MEDIA REQUIRED IMPORTED_TARGET libavcodec libavutil opus)
pkg_check_modules(SRTP REQUIRED IMPORTED_TARGET libsrtp2)
# Its pkg-config file names a folder that is not there.
find_path(USRSCTP_INCLUDE usrsctp.h REQUIRED)
if(WIN32) # a DLL keeps its names to itself, so either kind will do
    find_library(USRSCTP_LIBRARY NAMES usrsctp REQUIRED)
else()
    find_library(USRSCTP_LIBRARY NAMES libusrsctp.a usrsctp REQUIRED)
endif()
pkg_check_modules(QR REQUIRED IMPORTED_TARGET libqrencode)
if(UNIX AND NOT APPLE)
    pkg_check_modules(LINUX_MEDIA REQUIRED IMPORTED_TARGET libva libva-drm libdrm egl gl ffnvcodec)
endif()
qt_standard_project_setup(REQUIRES 6.8)
include(CTest)

if(WIN32)
    add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00 WINVER=0x0A00 NTDDI_VERSION=0x0A00000C
        "SCTP_STDINT_INCLUDE=<stdint.h>") # or usrsctp.h defines the integer types over again, as macros
endif()
add_compile_options(-Wall -Wextra -Wno-missing-field-initializers)

# Mouse, cursor, keyboard and shortcuts for a running stream.
file(GLOB INPUT_SOURCES CONFIGURE_DEPENDS src/input/*.cpp src/input/*.h)
if(WIN32)
    list(FILTER INPUT_SOURCES EXCLUDE REGEX "/(Wayland|X11|Pointer)[A-Za-z0-9]*\\.cpp$")
else()
    list(FILTER INPUT_SOURCES EXCLUDE REGEX "/Windows[A-Za-z0-9]*\\.cpp$")
endif()
add_library(kumori_input STATIC ${INPUT_SOURCES} src/stream/InputLink.h)
target_include_directories(kumori_input PUBLIC src)
target_link_libraries(kumori_input PUBLIC Qt6::Core Qt6::Gui Qt6::Quick)
if(WIN32)
    target_link_libraries(kumori_input PRIVATE comctl32)
endif()
if(UNIX AND NOT APPLE)
    pkg_check_modules(INPUT_LIBS REQUIRED IMPORTED_TARGET wayland-client wayland-cursor xkbcommon xkbregistry x11 xi xcursor)
    target_link_libraries(kumori_input PRIVATE PkgConfig::INPUT_LIBS)
    enable_language(C)
    find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
    pkg_get_variable(WAYLAND_PROTOCOLS wayland-protocols pkgdatadir)
    # cursor-shape names the tablet protocol, so that one has to be built in as well.
    foreach(protocol
            stable/tablet/tablet-v2
            stable/viewporter/viewporter
            unstable/idle-inhibit/idle-inhibit-unstable-v1
            staging/cursor-shape/cursor-shape-v1
            staging/pointer-warp/pointer-warp-v1
            unstable/keyboard-shortcuts-inhibit/keyboard-shortcuts-inhibit-unstable-v1
            unstable/pointer-constraints/pointer-constraints-unstable-v1
            unstable/relative-pointer/relative-pointer-unstable-v1)
        get_filename_component(name ${protocol} NAME)
        set(xml ${WAYLAND_PROTOCOLS}/${protocol}.xml)
        set(out ${CMAKE_CURRENT_BINARY_DIR}/wayland/${name})
        file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/wayland)
        add_custom_command(OUTPUT ${out}-client-protocol.h
            COMMAND ${WAYLAND_SCANNER} client-header ${xml} ${out}-client-protocol.h DEPENDS ${xml} VERBATIM)
        add_custom_command(OUTPUT ${out}-protocol.c
            COMMAND ${WAYLAND_SCANNER} private-code ${xml} ${out}-protocol.c DEPENDS ${xml} VERBATIM)
        target_sources(kumori_input PRIVATE ${out}-client-protocol.h ${out}-protocol.c)
    endforeach()
    target_include_directories(kumori_input PUBLIC ${CMAKE_CURRENT_BINARY_DIR}/wayland)
endif()

# The account, the library, settings and the player's state.
file(GLOB CORE_SOURCES CONFIGURE_DEPENDS src/core/*.cpp src/core/*.h src/gfn/*.cpp src/gfn/*.h src/app/*.cpp src/app/*.h
    src/pads/*.cpp src/pads/*.h src/ui/*.cpp src/ui/*.h src/stream/*.cpp src/stream/*.h src/stream/media/*.cpp src/stream/media/*.h src/stream/webrtc/*.cpp src/stream/webrtc/*.h src/stream/nvst/*.cpp src/stream/nvst/*.h)

qt_add_executable(kumori src/main.cpp ${CORE_SOURCES})
target_include_directories(kumori PRIVATE src src/app src/core src/gfn src/stream src/stream/media src/pads src/ui)
target_include_directories(kumori SYSTEM PRIVATE ${USRSCTP_INCLUDE})
file(GLOB_RECURSE QML_SOURCES CONFIGURE_DEPENDS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} qml/*.qml)
foreach(file ${QML_SOURCES})
    get_filename_component(name ${file} NAME)
    set_source_files_properties(${file} PROPERTIES QT_RESOURCE_ALIAS ${name})
endforeach()
set_source_files_properties(qml/Theme.qml qml/Nav.qml qml/Name.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
set(KUMORI_COMMIT "" CACHE STRING "Shown in Settings, under About")
target_compile_definitions(kumori PRIVATE KUMORI_COMMIT="${KUMORI_COMMIT}" KUMORI_VERSION="${PROJECT_VERSION}")
qt_add_qml_module(kumori URI Kumori VERSION 1.0 RESOURCE_PREFIX /qt/qml NO_PLUGIN QML_FILES ${QML_SOURCES})
file(GLOB SHADERS CONFIGURE_DEPENDS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} shaders/*.vert shaders/*.frag)
file(GLOB ASSETS CONFIGURE_DEPENDS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} assets/fonts/*.ttf assets/*.png assets/*.svg)
qt_add_resources(kumori assets PREFIX / FILES ${ASSETS})
qt_add_shaders(kumori shaders PREFIX / BATCHABLE PRECOMPILE OPTIMIZED FILES ${SHADERS})
# Before libdatachannel, which exports the same names from the copy it carries.
set(KUMORI_LIBRARIES ${USRSCTP_LIBRARY} kumori_input Qt6::Quick Qt6::Qml Qt6::Svg Qt6::Network Qt6::Concurrent
    Qt6::WebSockets QCoro::Core QCoro::Network ${KEYCHAIN}
    SDL3::SDL3 LibDataChannel::LibDataChannel OpenSSL::SSL OpenSSL::Crypto PkgConfig::SRTP PkgConfig::MEDIA PkgConfig::QR)
if(UNIX AND NOT APPLE)
    find_package(Qt6 REQUIRED COMPONENTS DBus)
    list(APPEND KUMORI_LIBRARIES PkgConfig::LINUX_MEDIA PkgConfig::INPUT_LIBS Qt6::DBus
        # That library keeps its state in globals, so the two copies must not find each other.
        -Wl,--exclude-libs,libusrsctp.a)
endif()
if(WIN32)
    # The window draws with textures the decoder made, which goes through Qt's own graphics layer.
    find_package(Qt6 REQUIRED COMPONENTS GuiPrivate)
    list(APPEND KUMORI_LIBRARIES Qt6::GuiPrivate d3d11 dxgi dwmapi winmm crypt32 ws2_32)
    enable_language(RC)
    configure_file(packaging/windows/kumori.rc.in kumori.rc @ONLY)
    target_sources(kumori PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/kumori.rc)
    set_target_properties(kumori PROPERTIES WIN32_EXECUTABLE TRUE)
endif()
target_link_libraries(kumori PRIVATE ${KUMORI_LIBRARIES})

if(WIN32)
    # Everything in one folder, which is how the installer and the zip have it.
    install(TARGETS kumori RUNTIME DESTINATION .)
    get_target_property(core Qt6::Core LOCATION)
    get_filename_component(KUMORI_DLL_FOLDERS ${core} DIRECTORY)
    find_path(KUMORI_QT_PLUGINS platforms/qwindows.dll PATHS ${KUMORI_DLL_FOLDERS}/../share/qt6/plugins ${KUMORI_DLL_FOLDERS}/../plugins NO_DEFAULT_PATH REQUIRED)
    get_filename_component(KUMORI_QT_QML ${KUMORI_QT_PLUGINS}/../qml ABSOLUTE)
    get_filename_component(KUMORI_LICENSES ${KUMORI_QT_PLUGINS}/../../licenses ABSOLUTE)
    foreach(prefix ${CMAKE_PREFIX_PATH})
        list(PREPEND KUMORI_DLL_FOLDERS ${prefix}/bin)
    endforeach()
    string(REPLACE ";" " " KUMORI_DLL_FOLDERS "${KUMORI_DLL_FOLDERS}")
    set(KUMORI_EXE ${CMAKE_CURRENT_BINARY_DIR}/kumori.exe)
    configure_file(packaging/windows/bundle.cmake.in bundle.cmake @ONLY)
    install(SCRIPT ${CMAKE_CURRENT_BINARY_DIR}/bundle.cmake)
else()
    install(TARGETS kumori RUNTIME DESTINATION bin)
endif()
if(UNIX AND NOT APPLE)
    include(GNUInstallDirs)
    install(FILES packaging/app.kumori.Kumori.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES packaging/app.kumori.Kumori.metainfo.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
    install(FILES assets/icon.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/512x512/apps RENAME app.kumori.Kumori.png)
endif()

if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_executable(input_test tests/input_test.cpp)
    target_link_libraries(input_test PRIVATE kumori_input Qt6::Test)
    add_test(NAME input COMMAND input_test)
    add_executable(pointer_lab EXCLUDE_FROM_ALL tests/pointer_lab.cpp)
    target_link_libraries(pointer_lab PRIVATE kumori_input Qt6::Quick)
    # What the window makes of a decoded picture. It draws with the app's own files.
    qt_add_executable(picture_test MANUAL_FINALIZATION tests/picture_test.cpp ${CORE_SOURCES})
    set_target_properties(picture_test PROPERTIES EXCLUDE_FROM_ALL TRUE)
    target_include_directories(picture_test PRIVATE src src/app src/core src/gfn src/stream src/stream/media src/pads src/ui)
    target_include_directories(picture_test SYSTEM PRIVATE ${USRSCTP_INCLUDE})
    target_compile_definitions(picture_test PRIVATE KUMORI_COMMIT="" KUMORI_VERSION="${PROJECT_VERSION}")
    qt_add_shaders(picture_test picture_shaders PREFIX / BATCHABLE PRECOMPILE OPTIMIZED FILES ${SHADERS})
    target_link_libraries(picture_test PRIVATE ${KUMORI_LIBRARIES} Qt6::Test)
    qt_finalize_executable(picture_test)
    # Each route against a pretend rig. The transport files need nothing from the interface.
    list(FILTER CORE_SOURCES INCLUDE REGEX "/src/(core|gfn|stream)/")
    add_library(transports STATIC EXCLUDE_FROM_ALL ${CORE_SOURCES})
    target_include_directories(transports PUBLIC src src/core src/gfn src/stream src/stream/media)
    target_include_directories(transports SYSTEM PUBLIC ${USRSCTP_INCLUDE})
    target_link_libraries(transports PUBLIC ${KUMORI_LIBRARIES})
    foreach(name rig webrig)
        add_executable(${name} EXCLUDE_FROM_ALL tests/${name}.cpp)
        target_link_libraries(${name} PRIVATE transports)
    endforeach()
endif()
