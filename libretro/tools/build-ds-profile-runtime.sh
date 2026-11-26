#!/bin/sh
# Build LLVM's profile writer for the same ARM/glibc target as DSperate.
set -eu
if [ "$#" -ne 2 ]; then
    echo "usage: $0 compiler-rt-source-directory output-archive" >&2
    exit 2
fi
runtime_src=$(cd "$1" && pwd)
archive_dir=$(dirname "$2")
mkdir -p "$archive_dir"
archive_path=$(cd "$archive_dir" && pwd)/$(basename "$2")
test -f "$runtime_src/lib/profile/InstrProfilingRuntime.cpp"
runtime_build=$(mktemp -d)
trap 'rm -rf "$runtime_build"' EXIT HUP INT TERM
for unit in GCDAProfiling InstrProfiling InstrProfilingInternal InstrProfilingValue InstrProfilingBuffer InstrProfilingFile InstrProfilingMerge InstrProfilingMergeFile InstrProfilingNameVar InstrProfilingVersionVar InstrProfilingWriter InstrProfilingPlatformAIX InstrProfilingPlatformDarwin InstrProfilingPlatformFuchsia InstrProfilingPlatformLinux InstrProfilingPlatformOther InstrProfilingPlatformWindows InstrProfilingUtil; do
    zig cc -target arm-linux-gnueabihf.2.17.0 -mcpu=cortex_a7 -O2 -fPIC \
        -DCOMPILER_RT_HAS_ATOMICS=1 -DCOMPILER_RT_HAS_FCNTL_LCK=1 \
        -DCOMPILER_RT_HAS_FLOCK=1 -DCOMPILER_RT_HAS_UNAME=1 \
        -I"$runtime_src/include" -I"$runtime_src/lib" \
        -c "$runtime_src/lib/profile/$unit.c" -o "$runtime_build/$unit.o"
done
zig c++ -target arm-linux-gnueabihf.2.17.0 -mcpu=cortex_a7 -O2 -fPIC -nostdinc++ \
    -I"$runtime_src/include" -I"$runtime_src/lib" \
    -c "$runtime_src/lib/profile/InstrProfilingRuntime.cpp" -o "$runtime_build/InstrProfilingRuntime.o"
zig ar rcs "$archive_path" "$runtime_build"/*.o
