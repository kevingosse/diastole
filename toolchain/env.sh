# For working on the engine's core in Git Bash: puts `blood` and `clang` into the PATH, set up as in build.cmd.
#
#   . toolchain/env.sh
T="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
export PATH="$T/blood/bin:$T/llvm/bin:$PATH"
export BLOOD_CC="$(cygpath -w "$T/llvm/bin/clang.exe")"
