# Paths used by the scripts. Set them in the environment or in local.env (not in Git).
[ -f "$(dirname "${BASH_SOURCE[0]}")/local.env" ] && . "$(dirname "${BASH_SOURCE[0]}")/local.env"
: "${LLVM_MINGW:?set LLVM_MINGW to the llvm-mingw folder (see README, Build)}"
: "${PYTHON:=python}"
: "${GAME_DIR:=/c/Program Files (x86)/Steam/steamapps/common/Cyberpunk 2077}"
T="$LLVM_MINGW/bin"
MH=third_party/minhook
