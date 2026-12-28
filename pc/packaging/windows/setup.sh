#!/bin/bash
# Gets everything the Windows build needs. For the CLANG64 shell of MSYS2 (https://www.msys2.org):
#
#   packaging/windows/setup.sh
#   cmake -B build -G Ninja -DCMAKE_PREFIX_PATH="$(cygpath -m "$PWD/build/deps")"
#   ninja -C build
#   cmake --install build --prefix build/Kumori     (a folder that runs on any computer)
set -euo pipefail
[ "${MSYSTEM:-}" = CLANG64 ] || { echo "Run this in the CLANG64 shell of MSYS2."; exit 1; }
cd "$(dirname "$0")/../.."

p=$MINGW_PACKAGE_PREFIX
pacman -S --needed --noconfirm git make diffutils zip \
    $p-clang $p-lld $p-llvm-tools $p-cmake $p-ninja $p-pkgconf $p-ccache $p-nasm $p-nsis \
    $p-qt6-base $p-qt6-declarative $p-qt6-svg $p-qt6-websockets $p-qt6-shadertools $p-spirv-tools $p-qt6-imageformats $p-vulkan-headers \
    $p-sdl3 $p-opus $p-dav1d $p-libsrtp $p-usrsctp $p-openssl $p-qrencode

# Three libraries are built here: MSYS2 has no libdatachannel, its QCoro lacks part of itself, and
# its FFmpeg brings a hundred megabytes of formats that are never played.
deps=$PWD/build/deps
[ -e "$deps/done" ] && exit
rm -rf "$deps" build/src
mkdir -p "$deps" build/src
to=$(cygpath -m "$deps")
cd build/src

curl -sSfLO https://ffmpeg.org/releases/ffmpeg-9.0.2.tar.xz
echo "8c3850283eb25fa026482078a04051e0be17347b09ef81a0849bec15a96e002e  ffmpeg-9.0.2.tar.xz" | sha256sum -c
tar -xf ffmpeg-9.0.2.tar.xz
(
    cd ffmpeg-9.0.2
    ./configure --prefix="$to" --target-os=mingw64 --arch=x86_64 --cc=clang --cxx=clang++ \
        --ar=llvm-ar --ranlib=llvm-ranlib --nm=llvm-nm --strip=llvm-strip --pkg-config=pkgconf \
        --enable-shared --disable-static --disable-everything --disable-autodetect --disable-programs --disable-doc \
        --disable-avfilter --disable-swscale --disable-swresample --disable-avdevice --disable-network \
        --enable-d3d11va --enable-libdav1d --enable-decoder=h264,hevc,av1,libdav1d,aac --enable-parser=h264,hevc,av1,aac --enable-demuxer=mov \
        --enable-hwaccel=h264_d3d11va,h264_d3d11va2,hevc_d3d11va,hevc_d3d11va2,av1_d3d11va,av1_d3d11va2
    make -j"$(nproc)" install
    install -D COPYING.LGPLv2.1 "$deps/share/licenses/ffmpeg/COPYING.LGPLv2.1"
)

fetch() # name, address, commit
{
    git init -q "$1"
    git -C "$1" fetch -q --depth 1 "$2" "$3"
    git -C "$1" checkout -q FETCH_HEAD
    git -C "$1" submodule update -q --init --recursive --depth 1
}
build() # name, options
{
    cmake -S "$1" -B "$1/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$to" "${@:2}"
    ninja -C "$1/build" install
    install -D "$1/LICENSE" "$deps/share/licenses/$1/LICENSE"
}

# The copy of usrsctp inside expects Microsoft's own compiler to have declared these.
cat > windows.h.in <<'C'
#define _CRT_RAND_S
#include <stdlib.h>
#ifndef min
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))
#endif
C
fetch libdatachannel https://github.com/paullouisageneau/libdatachannel.git af4d275e6a61ba3da7ed83dec8d2edb63f51a2bc # 0.25.0
build libdatachannel -DNO_WEBSOCKET=ON -DNO_EXAMPLES=ON -DNO_TESTS=ON -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
    "-DCMAKE_C_FLAGS=-include $(cygpath -m "$PWD/windows.h.in")"

fetch qcoro https://github.com/qcoro/qcoro.git 98f23d8d8d67e9e24217d268927faec97c713fb0 # 0.13.0
build qcoro -DBUILD_SHARED_LIBS=OFF -DUSE_QT_VERSION=6 -DBUILD_TESTING=OFF -DQCORO_BUILD_EXAMPLES=OFF \
    -DQCORO_WITH_QTDBUS=OFF -DQCORO_WITH_QML=OFF -DQCORO_WITH_QTQUICK=OFF -DQCORO_WITH_QTWEBSOCKETS=OFF

touch "$deps/done"
