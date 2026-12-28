set -euo pipefail; cd "$(dirname "${BASH_SOURCE[0]}")/.."; . ./env.sh; mkdir -p build/log
SHADER=build/PhotoBokeh.hlsl; join_shader
compile() { "$T/x86_64-w64-mingw32-clang++" -std=c++20 -O2 -static -Wno-unused-function -Wno-c23-extensions -I$MH/include "tests/$1.cpp" build/obj/*.o -o "build/$1.exe" -luuid -lgdi32 "${@:2}"; }
