#!/bin/sh
# What opens .7z and .rar files on the page: libarchive (with zlib, bzip2 and xz's liblzma) as WebAssembly, unpack/unpack.c around it.
# README.md: EM, EM_CONFIG. The sources are fetched once, checked by hash. Out: build/builder/wasm/unpack.js and .wasm.
set -e
cd "$(dirname "$0")/.."
E=${EM:?set EM to the Emscripten folder}
export EM_CONFIG
W=$PWD/build/builder/wasm A=$PWD/build/builder/archive HERE=$PWD/builder/unpack
mkdir -p "$W" "$A"
get() {
  [ -f "$A/$2" ] || { curl -fsSL -o "$A/$2.part" "$1/$2" && mv "$A/$2.part" "$A/$2"; }
  echo "$3  $A/$2" | sha256sum -c --quiet
  [ -d "$A/${2%.tar.*}" ] || tar -xf "$A/$2" -C "$A" --no-same-owner
}
get https://www.libarchive.org/downloads libarchive-3.8.12.tar.xz eee4c0cd98fd69ca77fa1d8aaca8fc5ecbb93551f3f577ab4fa81cee86faa950
get https://github.com/tukaani-project/xz/releases/download/v5.8.5 xz-5.8.5.tar.gz 7393bd41ebac79c9817547f27b599a55db5574978f5902453f5a9e6665fec789
get https://github.com/madler/zlib/releases/download/v1.4 zlib-1.4.tar.gz 02dd159783677a749c04adbdd02b55b8a2bcc7e054f51b76b549199a916ad584
get https://sourceware.org/pub/bzip2 bzip2-1.0.8.tar.gz ab5a03176ee106d3f0fa90e381da478ddae405918153cca248e682cd0c4a2269
# No machine's folders in the program; an overrun of a buffer on the stack stops it.
F="-O2 -fstack-protector-strong -ffile-prefix-map=$PWD=."
P=$A/out
if [ ! -f "$P/lib/libarchive.a" ]; then
  (cd "$A/zlib-1.4" && CFLAGS="$F" "$E/emconfigure" ./configure --static --prefix="$P" && "$E/emmake" make -j"${JOBS:-4}" libz.a && mkdir -p "$P/lib" "$P/include" && cp libz.a "$P/lib" && cp zlib.h zconf.h "$P/include")
  (cd "$A/bzip2-1.0.8" && "$E/emmake" make -j"${JOBS:-4}" CC="$E/emcc" AR="$E/emar" RANLIB="$E/emranlib" CFLAGS="$F" libbz2.a && cp libbz2.a "$P/lib" && cp bzlib.h "$P/include")
  (cd "$A/xz-5.8.5" && CFLAGS="$F" "$E/emconfigure" ./configure --host=wasm32-unknown-emscripten --prefix="$P" --disable-shared --disable-threads --disable-encoders --disable-xz --disable-xzdec \
    --disable-lzmadec --disable-lzmainfo --disable-scripts --disable-doc --disable-nls --disable-lzip-decoder && "$E/emmake" make -j"${JOBS:-4}" && make install)
  (cd "$A/libarchive-3.8.12" && CFLAGS="$F" CPPFLAGS="-I$P/include" LDFLAGS="-L$P/lib" "$E/emconfigure" ./configure --host=wasm32-unknown-emscripten --prefix="$P" --disable-shared --disable-bsdtar \
    --disable-bsdcpio --disable-bsdcat --disable-bsdunzip --disable-acl --disable-xattr --without-zstd --without-lz4 --without-lzo2 --without-libb2 --without-iconv --without-xml2 --without-expat --without-openssl \
    --without-nettle --without-mbedtls --without-cng --without-libregex && "$E/emmake" make -j"${JOBS:-4}" libarchive.la && make install-libLTLIBRARIES install-includeHEADERS)
fi
# 768 MB at most: a dictionary of half a gigabyte still fits, and an archive that asks for more is refused.
"$E/emcc" $F -Wall -Wextra -Werror "$HERE/unpack.c" -I"$P/include" -L"$P/lib" -larchive -llzma -lbz2 -lz -o "$W/unpack.js" \
  -sALLOW_MEMORY_GROWTH -sMAXIMUM_MEMORY=768MB -sSTACK_SIZE=2MB -sMODULARIZE -sWASM_ASYNC_COMPILATION=0 -sEXPORT_NAME=unpacker -sFILESYSTEM=0 -sENVIRONMENT=worker \
  -sEXPORTED_RUNTIME_METHODS=HEAPU8,UTF8ToString -sINCOMING_MODULE_JS_API=wasmBinary,print,printErr
ls -l "$W/unpack.js" "$W/unpack.wasm"
