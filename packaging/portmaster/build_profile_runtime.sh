#!/usr/bin/env bash
# Builds the aarch64 profile runtime that a --pgo-generate build links, inside
# the container scripts/build_portmaster.sh starts: the container's clang has
# only its own architecture's. Makes OUT, a copy of clang's resource dir with
# libclang_rt.profile for aarch64 added, from the LLVM release the container's
# libc++ comes from (the same version as its clang).
#
#   build_profile_runtime.sh OUT VERSION SHA256
set -euo pipefail

out="${1:?output directory}"
version="${2:?LLVM version}"
sha256="${3:?LLVM source sha256}"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

curl -fsSL -o "$work/llvm.tar.xz" \
    "https://github.com/llvm/llvm-project/releases/download/llvmorg-${version}/llvm-project-${version}.src.tar.xz"
echo "${sha256}  $work/llvm.tar.xz" | sha256sum -c
tar -xJf "$work/llvm.tar.xz" -C "$work" \
    "llvm-project-${version}.src/compiler-rt/lib/profile" "llvm-project-${version}.src/compiler-rt/include/profile"
src="$work/llvm-project-${version}.src/compiler-rt"

rm -rf "$out"
cp -r "$(clang-19 -print-resource-dir)" "$out"
mkdir -p "$work/obj" "$out/lib/linux" "$out/lib/aarch64-unknown-linux-gnu"
for file in "$src"/lib/profile/*.c "$src"/lib/profile/*.cpp; do
    case "$file" in *Windows* | *Darwin* | *BSD* | *Fuchsia* | *AIX* | *Other*) continue ;; esac
    /opt/cross/bin/aarch64-linux-gnu-clang -O2 -fPIC -fno-builtin -Wno-unused-command-line-argument \
        -DCOMPILER_RT_HAS_UNAME=1 -DCOMPILER_RT_HAS_ATOMICS=1 -DCOMPILER_RT_HAS_FCNTL_LCK=1 \
        -I"$src/include" -I"$src/lib" -c "$file" -o "$work/obj/$(basename "$file").o"
done
llvm-ar-19 rcs "$out/lib/linux/libclang_rt.profile-aarch64.a" "$work"/obj/*.o
# clang looks under either name, depending on how it was configured.
cp "$out/lib/linux/libclang_rt.profile-aarch64.a" "$out/lib/aarch64-unknown-linux-gnu/libclang_rt.profile.a"
echo "profile runtime in $out"
