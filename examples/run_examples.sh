#!/bin/sh
# Run and verify all Lumen examples in debug and release modes, plus native tests and formatting.
#
# Usage:
#   ./examples/run_examples.sh [path-to-lumen] [--san]

set -u

trap 'rm -f /tmp/lumen_ex_out_$$.txt /tmp/lumen_ex_err_$$.txt /tmp/lumen_ex_test_$$.txt /tmp/lumen_ex_bench_$$.txt /tmp/lumen_ex_fmt_$$.txt' EXIT INT TERM

LUMEN="${1:-./lumen}"
SAN_MODE="${2:-}"
PASS=0
FAIL=0

EXTRA_FLAGS="--cflag -Wall --cflag -Wextra --cflag -Werror"
if [ "$SAN_MODE" = "--san" ]; then
    EXTRA_FLAGS="$EXTRA_FLAGS --cflag -fsanitize=address,undefined --cflag -fno-sanitize-recover=all --cflag -fno-omit-frame-pointer"
fi

run_example() {
    target="$1"
    mode_flag="$2"
    label="$target"
    if [ -n "$mode_flag" ]; then
        label="$target $mode_flag"
    fi

    out_file="/tmp/lumen_ex_out_$$.txt"
    err_file="/tmp/lumen_ex_err_$$.txt"

    # shellcheck disable=SC2086
    "$LUMEN" run "$target" $mode_flag $EXTRA_FLAGS >"$out_file" 2>"$err_file"
    rc=$?

    if [ "$rc" -ne 0 ]; then
        echo "FAIL [$label]: exited with code $rc"
        cat "$err_file"
        cat "$out_file"
        FAIL=$((FAIL + 1))
    else
        echo "PASS [$label]"
        PASS=$((PASS + 1))
    fi

    rm -f "$out_file" "$err_file"
}

run_test_suite() {
    label="$1"
    shift
    out_file="/tmp/lumen_ex_test_$$.txt"

    # shellcheck disable=SC2086
    "$LUMEN" test "$@" $EXTRA_FLAGS >"$out_file" 2>&1
    rc=$?

    if [ "$rc" -ne 0 ]; then
        echo "FAIL [$label]: lumen test exited $rc"
        cat "$out_file"
        FAIL=$((FAIL + 1))
    else
        echo "PASS [$label]"
        PASS=$((PASS + 1))
    fi

    rm -f "$out_file"
}

# 1. Single-file runnable examples (debug + release)
for f in examples/[0-9][0-9]_*.lm; do
    [ -f "$f" ] || continue
    run_example "$f" ""
    run_example "$f" "--release"
done

# 2. Multi-file directory examples (debug + release)
for d in examples/[0-9][0-9]_*/; do
    [ -d "$d" ] || continue
    if [ -f "${d}main.lm" ]; then
        run_example "$d" ""
        run_example "$d" "--release"
    fi
done

# 3. Native unit test and benchmark examples (standard + deterministic scheduler)
if [ -d examples/13_testing ]; then
    run_test_suite "lumen test examples/13_testing" examples/13_testing
    run_test_suite "lumen test --deterministic examples/13_testing" --deterministic --seed 42 examples/13_testing
    bench_out="/tmp/lumen_ex_bench_$$.txt"
    # shellcheck disable=SC2086
    "$LUMEN" bench examples/13_testing --benchtime 15 $EXTRA_FLAGS >"$bench_out" 2>&1
    rc=$?
    if [ "$rc" -ne 0 ]; then
        echo "FAIL [lumen bench examples/13_testing]: lumen bench exited $rc"
        cat "$bench_out"
        FAIL=$((FAIL + 1))
    else
        echo "PASS [lumen bench examples/13_testing]"
        PASS=$((PASS + 1))
    fi
    rm -f "$bench_out"
fi

# 4. Canonical formatting check on all example files
fmt_err="/tmp/lumen_ex_fmt_$$.txt"
"$LUMEN" fmt --check examples >"$fmt_err" 2>&1
rc=$?
if [ "$rc" -ne 0 ]; then
    echo "FAIL [lumen fmt --check examples]"
    cat "$fmt_err"
    FAIL=$((FAIL + 1))
else
    echo "PASS [lumen fmt --check examples]"
    PASS=$((PASS + 1))
fi
rm -f "$fmt_err"

echo "=== Lumen Examples Suite: $PASS passed, $FAIL failed ==="
[ "$FAIL" -eq 0 ]
