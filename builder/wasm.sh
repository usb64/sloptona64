#!/bin/sh
# The converters as WebAssembly: build/builder/wasm (README.md: EM, EM_CONFIG, LIBDRAGON). NODE=1: able to read this
# machine's files too (run.mjs), for tests.
set -e
cd "$(dirname "$0")/interp"
E=${EM:?set EM to the Emscripten folder} TD=${LIBDRAGON:?set LIBDRAGON to the source folder}/tools
export EM_CONFIG TD
W=../../build/builder/wasm N=
if [ -n "$NODE" ]; then N=",NODEFS -lnodefs.js" W=../../build/builder/wasm-node; fi
mkdir -p $W
# The programs name their source files in error messages: without this machine's folders (an account's name is one of them).
A="-fwasm-exceptions -ffile-prefix-map=$LIBDRAGON=libdragon -ffile-prefix-map=$(cd ../..; pwd)=."
B=; [ "$(cat $W/flags 2>/dev/null)" = "$A" ] || B=-B       # other options than last time: everything anew
for f in Makefile n64tools.mk; do
make $B -s -j${JOBS:-4} -f $f OUT=$W OPT=-O2 CXX=$E/em++ CC=$E/emcc EXE=.js EXTRA="$A" LINK="-fwasm-exceptions \
 -sALLOW_MEMORY_GROWTH -sMAXIMUM_MEMORY=4GB -sSTACK_SIZE=8MB -sMODULARIZE -sWASM_ASYNC_COMPILATION=0 -sEXPORT_NAME=tool_@NAME@ \
 -sEXPORTED_RUNTIME_METHODS=FS,callMain$N -sFORCE_FILESYSTEM -sINVOKE_RUN=0 -sEXIT_RUNTIME=0 -sENVIRONMENT=${NODE:+node,}worker" "$@"
done
echo "$A" > $W/flags
