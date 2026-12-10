#!/usr/bin/env bash
#
# mayhem/build.sh — Gittyup fuzz harnesses + the lexer_test oracle.
#
# 1) Configure upstream's CMake build in build-fuzz/ with the sanitizer flags and build only the
#    libraries the harnesses need (index, git and their deps: conf, util, lpeg, lua, libgit2), so
#    the fuzzed code is instrumented. The GUI is not built.
# 2) Compile each mayhem/harnesses/fuzz_*.cpp with the exact compile flags CMake used for
#    src/index/Index.cpp (from compile_commands.json), linked once with libFuzzer and once with
#    the standalone driver.
# 3) Build upstream's lexer_test (src/index) in build-tests/ with normal flags; mayhem/test.sh
#    runs it against golden output.
# Both build dirs match upstream's `build*` .gitignore entry. Re-runnable and offline: every
# dependency is a submodule in the checkout, an apt package, or the Scintilla source the Dockerfile
# pre-fetched into /opt/toolchains/deps (upstream's CMake would otherwise download it).
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
: "${SRC:=/mayhem}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS
cd "$SRC"

COMMON_CMAKE=(-G Ninja -DCMAKE_BUILD_TYPE=Release -DUSE_SYSTEM_GIT=ON -DENABLE_UPDATE_OVER_GUI=OFF
              -DENABLE_TESTS=OFF -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
              -DFETCHCONTENT_FULLY_DISCONNECTED=ON
              -DFETCHCONTENT_SOURCE_DIR_SCINTILLA=/opt/toolchains/deps/scintilla-5.6.6/src)

# -fsanitize=fuzzer-no-link adds SanCov edge instrumentation to the project code (when sanitizers
# are on); harnesses get the full -fsanitize=fuzzer at link time.
COV=""
[ -n "$SANITIZER_FLAGS" ] && COV="-fsanitize=fuzzer-no-link"
FUZZ_FLAGS="$SANITIZER_FLAGS $COV $DEBUG_FLAGS"
# libgit2's bundled sha1dc reads words through unaligned pointers by design on x86, which UBSan
# reports on every hash; its own switch selects the aligned code path instead (sha1.c, line 125).
FUZZ_CFLAGS="$FUZZ_FLAGS -DSHA1DC_FORCE_ALIGNED_ACCESS"

# 1) sanitized project libraries
cmake -S . -B build-fuzz "${COMMON_CMAKE[@]}" \
  -DCMAKE_C_FLAGS="$FUZZ_CFLAGS" -DCMAKE_CXX_FLAGS="$FUZZ_FLAGS"
cmake --build build-fuzz -j"$MAYHEM_JOBS" --target index git

# compile flags of src/index/Index.cpp (includes, defines, -std) for the harnesses
HFLAGS=$(python3 - build-fuzz/compile_commands.json <<'PY'
import json, shlex, sys
for e in json.load(open(sys.argv[1])):
    if e["file"].endswith("src/index/Index.cpp"):
        a = shlex.split(e["command"])[1:]
        out, skip = [], False
        for x in a:
            if skip: skip = False; continue
            if x in ("-o", "-c", "-MF", "-MT"): skip = True; continue
            if x.endswith("Index.cpp") or x in ("-MD",): continue
            out.append(x)
        print(" ".join(shlex.quote(x) for x in out)); break
PY
)
[ -n "$HFLAGS" ] || { echo "could not read compile flags for Index.cpp" >&2; exit 1; }
# Static archives CMake produced, resolved as one group (their mutual order does not matter then).
mapfile -t LIBS < <(find build-fuzz -name '*.a' | sort)
QTLIBS=$(pkg-config --libs Qt6Concurrent Qt6Core5Compat Qt6Network Qt6Gui Qt6Core)
SYSLIBS="$(pkg-config --libs libssh2 openssl zlib) -ldl -lpthread"

$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c mayhem/lsan_off.cc -o build-fuzz/lsan_off.o
$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o build-fuzz/standalone_main.o
for src in mayhem/harnesses/fuzz_*.cpp; do
  name=$(basename "$src" .cpp)
  eval "$CXX $HFLAGS" $FUZZ_FLAGS -I"$SRC/src" -I"$SRC/mayhem/harnesses" -c "$src" -o "build-fuzz/$name.o"
  $CXX $FUZZ_FLAGS $LIB_FUZZING_ENGINE "build-fuzz/$name.o" build-fuzz/lsan_off.o \
    -Wl,--start-group "${LIBS[@]}" -Wl,--end-group $QTLIBS $SYSLIBS -o "$SRC/$name"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS "build-fuzz/$name.o" build-fuzz/standalone_main.o build-fuzz/lsan_off.o \
    -Wl,--start-group "${LIBS[@]}" -Wl,--end-group $QTLIBS $SYSLIBS -o "$SRC/$name-standalone"
done

# 3) oracle: upstream's lexer_test with the project's normal flags
cmake -S . -B build-tests "${COMMON_CMAKE[@]}" \
  -DCMAKE_C_FLAGS="$COVERAGE_FLAGS" -DCMAKE_CXX_FLAGS="$COVERAGE_FLAGS"
cmake --build build-tests -j"$MAYHEM_JOBS" --target lexer_test
