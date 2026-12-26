#!/bin/sh
# Compile-time check tests for include/config.h (Module 1).
#
#   ok_*.cpp    must compile.
#   fail_*.cpp  must FAIL to compile, and the compiler output must contain the
#               text on the file's "// EXPECT:" line (so it fails for the
#               intended reason, not some other error).
#
# Kept outside test/native and test/embedded so these expected failures never
# run as part of `pio test`. Syntax-only: nothing is linked or written.
#
# First, a source check that C++ itself can't do: every `constexpr Gpio k... =`
# declaration in config.h (except kNoPin) must appear exactly once in
# kPinAssignments.
#
# Usage: test/compile_fail/run.sh [compiler ...]   (default: c++)
# VISIONX_INCLUDE_DIR overrides the directory holding config.h (for testing a
# modified copy).
set -u
here=$(cd "$(dirname "$0")" && pwd)
include="${VISIONX_INCLUDE_DIR:-$here/../../include}"
[ $# -gt 0 ] || set -- c++
total_failed=0

echo "== pin list completeness ($include/config.h)"
declared=$(grep -oE 'constexpr Gpio k[A-Za-z0-9]+ =' "$include/config.h" | awk '{print $3}' |
  grep -vx kNoPin | sort)
listed=$(sed -n '/^constexpr Gpio kPinAssignments\[\] = {/,/^};/p' "$include/config.h" |
  tr -c 'A-Za-z0-9\n' '\n' | grep -E '^k[A-Z]' | grep -vx kPinAssignments)
listed_sorted=$(printf '%s\n' "$listed" | sort)
if [ -z "$declared" ]; then
  total_failed=$((total_failed + 1)); echo "FAIL  no pin declarations found"
elif [ "$declared" != "$listed_sorted" ]; then
  total_failed=$((total_failed + 1)); echo "FAIL  kPinAssignments does not match the declarations"
  printf '%s\n' "$declared" > "${TMPDIR:-/tmp}/vx_declared.$$"
  printf '%s\n' "$listed_sorted" | diff "${TMPDIR:-/tmp}/vx_declared.$$" - | sed 's/^/      /'
  rm -f "${TMPDIR:-/tmp}/vx_declared.$$"
else
  echo "PASS  $(printf '%s\n' "$declared" | wc -l | tr -d ' ') pin constants, each listed once"
fi

for cxx in "$@"; do
  passed=0
  failed=0
  echo "== $cxx"
  for src in "$here"/ok_*.cpp "$here"/fail_*.cpp; do
    name=$(basename "$src")
    out=$("$cxx" -std=c++11 -Wall -Wextra -Werror -fsyntax-only -I "$include" "$src" 2>&1)
    rc=$?
    case "$name" in
      ok_*)
        if [ $rc -eq 0 ]; then
          passed=$((passed + 1)); echo "PASS  $name (compiled)"
        else
          failed=$((failed + 1)); echo "FAIL  $name (expected to compile)"; echo "$out" | head -20
        fi ;;
      fail_*)
        expect=$(sed -n 's|^// EXPECT: ||p' "$src")
        if [ $rc -eq 0 ]; then
          failed=$((failed + 1)); echo "FAIL  $name (compiled, expected a failure)"
        elif [ -z "$expect" ]; then
          failed=$((failed + 1)); echo "FAIL  $name (no EXPECT line)"
        elif printf '%s' "$out" | grep -qF -- "$expect"; then
          passed=$((passed + 1)); echo "PASS  $name (rejected: $expect)"
        else
          failed=$((failed + 1)); echo "FAIL  $name (rejected for another reason)"; echo "$out" | head -20
        fi ;;
    esac
  done
  echo "$passed passed, $failed failed"
  total_failed=$((total_failed + failed))
done

[ $total_failed -eq 0 ]
