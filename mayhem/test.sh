#!/usr/bin/env bash
#
# mayhem/test.sh — known-answer test of Gittyup's source lexers (the code the indexer runs over
# every file of a repository). Runs upstream's own src/index/lexer_test program (built by
# mayhem/build.sh with normal flags in build-tests/) on each file in mayhem/oracle/input/ and diffs
# its token listing against mayhem/oracle/expected/<file>.out. One test case per input file.
set -uo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${SRC:=/mayhem}"
cd "$SRC"

emit_ctrf() {
  local tool="$1" passed="$2" failed="$3" skipped="${4:-0}" pending="${5:-0}" other="${6:-0}"
  local tests=$(( passed + failed + skipped + pending + other ))
  cat > "${CTRF_REPORT:-$SRC/ctrf-report.json}" <<JSON
{
  "results": {
    "tool": { "name": "$tool" },
    "summary": {
      "tests": $tests,
      "passed": $passed,
      "failed": $failed,
      "pending": $pending,
      "skipped": $skipped,
      "other": $other
    }
  }
}
JSON
  printf 'CTRF {"results":{"tool":{"name":"%s"},"summary":{"tests":%d,"passed":%d,"failed":%d,"pending":%d,"skipped":%d,"other":%d}}}\n' \
    "$tool" "$tests" "$passed" "$failed" "$pending" "$skipped" "$other"
  [ "$failed" -eq 0 ]
}

LEXER_TEST="$SRC/build-tests/src/index/lexer_test"
if [ ! -x "$LEXER_TEST" ]; then
  echo "missing $LEXER_TEST — run mayhem/build.sh first" >&2
  emit_ctrf "lexer_test-golden" 0 1
  exit 1
fi

export QT_QPA_PLATFORM=offscreen
passed=0 failed=0
work=$(mktemp -d "${TMPDIR:-/tmp}/gittyup-test.XXXXXX")
for input in mayhem/oracle/input/*; do
  name=$(basename "$input")
  expected="mayhem/oracle/expected/$name.out"
  # Run from the input dir so the printed path is just the file name.
  (cd mayhem/oracle/input && "$LEXER_TEST" "$name") > "$work/$name.out" 2>"$work/$name.err"
  if [ -s "$expected" ] && diff -u "$expected" "$work/$name.out"; then
    echo "PASS $name"; passed=$((passed + 1))
  else
    echo "FAIL $name"; failed=$((failed + 1))
  fi
done
rm -rf "$work"
emit_ctrf "lexer_test-golden" "$passed" "$failed"
