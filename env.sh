[ -f "$(dirname "${BASH_SOURCE[0]}")/local.env" ] && . "$(dirname "${BASH_SOURCE[0]}")/local.env"
: "${LLVM_MINGW:?set LLVM_MINGW to the llvm-mingw folder (see README, Build)}"
: "${PYTHON:=python}"
: "${GAME_DIR:=/c/Program Files (x86)/Steam/steamapps/common/Cyberpunk 2077}"
T="$LLVM_MINGW/bin"
MH=third_party/minhook
SHADER_PARTS="settings lens gather fill blur_size hair first_pass last_pass see_through"
join_shader() { mkdir -p build; for p in $SHADER_PARTS; do cat "src/shaders/$p.hlsl"; done > build/shader.$$; cmp -s build/shader.$$ build/PhotoBokeh.hlsl && rm build/shader.$$ || mv build/shader.$$ build/PhotoBokeh.hlsl; }
