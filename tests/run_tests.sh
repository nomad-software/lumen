#!/bin/sh
set -u

trap 'rm -f /tmp/lumen_test_out_$$.txt /tmp/lumen_test_err_$$.txt /tmp/lumen_test_failbin_$$ /tmp/lumen_test_trapbin_$$ /tmp/lumen_utest_out_$$.txt /tmp/lumen_tooling_out_$$.txt' EXIT INT TERM

LUMEN="${1:-./lumen}"
SAN_MODE="${2:-}"
PASS=0
FAIL=0

EXTRA_FLAGS="--cflag -Wall --cflag -Wextra --cflag -Werror"
if [ "$SAN_MODE" = "--san" ]; then
    EXTRA_FLAGS="$EXTRA_FLAGS --cflag -fsanitize=address,undefined --cflag -fno-sanitize-recover=all --cflag -fno-omit-frame-pointer"
elif [ "$SAN_MODE" = "--tsan" ]; then
    EXTRA_FLAGS="$EXTRA_FLAGS --cflag -fsanitize=thread --cflag -fno-omit-frame-pointer"
fi

run_pass_test() {
    target="$1"
    name="$2"
    src="$3"
    mode_flag="$4"

    exp_exit=$(grep '^// EXPECT_EXIT:' "$src" | head -n 1 | sed 's/^\/\/ EXPECT_EXIT: *//')
    [ -z "$exp_exit" ] && exp_exit=0
    exp_out=$(grep '^// EXPECT_STDOUT:' "$src" | sed 's/^\/\/ EXPECT_STDOUT: *//')

    out_file="/tmp/lumen_test_out_$$.txt"
    err_file="/tmp/lumen_test_err_$$.txt"

    # shellcheck disable=SC2086
    "$LUMEN" run "$target" $mode_flag $EXTRA_FLAGS >"$out_file" 2>"$err_file"
    rc=$?

    if [ "$rc" -ne "$exp_exit" ]; then
        echo "FAIL [$name $mode_flag]: exit code $rc (expected $exp_exit)"
        cat "$err_file"
        cat "$out_file"
        FAIL=$((FAIL + 1))
        rm -f "$out_file" "$err_file"
        return
    fi

    if [ -n "$exp_out" ]; then
        actual_out=$(cat "$out_file")
        if [ "$actual_out" != "$exp_out" ]; then
            echo "FAIL [$name $mode_flag]: stdout mismatch"
            echo "  expected: $exp_out"
            echo "  actual:   $actual_out"
            FAIL=$((FAIL + 1))
            rm -f "$out_file" "$err_file"
            return
        fi
    fi

    PASS=$((PASS + 1))
    rm -f "$out_file" "$err_file"
}

run_fail_test() {
    target="$1"
    name="$2"
    src="$3"

    exp_err=$(grep '^// EXPECT_ERROR:' "$src" | head -n 1 | sed 's/^\/\/ EXPECT_ERROR: *//')
    err_file="/tmp/lumen_test_err_$$.txt"
    bin_file="/tmp/lumen_test_failbin_$$"

    # shellcheck disable=SC2086
    "$LUMEN" build "$target" $EXTRA_FLAGS -o "$bin_file" >/dev/null 2>"$err_file"
    rc=$?
    rm -f "$bin_file"

    if [ "$rc" -eq 0 ]; then
        echo "FAIL [$name]: expected compile failure, but succeeded"
        FAIL=$((FAIL + 1))
        rm -f "$err_file"
        return
    fi

    if [ -n "$exp_err" ]; then
        if ! grep -Fqi "$exp_err" "$err_file"; then
            echo "FAIL [$name]: error message did not contain '$exp_err'"
            cat "$err_file"
            FAIL=$((FAIL + 1))
            rm -f "$err_file"
            return
        fi
    fi

    PASS=$((PASS + 1))
    rm -f "$err_file"
}

run_trap_test() {
    target="$1"
    name="$2"
    src="$3"

    bin_file="/tmp/lumen_test_trapbin_$$"
    err_file="/tmp/lumen_test_err_$$.txt"

    # shellcheck disable=SC2086
    "$LUMEN" build "$target" $EXTRA_FLAGS -o "$bin_file" >/dev/null 2>"$err_file"
    rc=$?
    if [ "$rc" -ne 0 ]; then
        echo "FAIL [$name]: expected trap test to compile, but failed:"
        cat "$err_file"
        FAIL=$((FAIL + 1))
        rm -f "$bin_file" "$err_file"
        return
    fi

    "$bin_file" >/dev/null 2>"$err_file"
    rc=$?
    rm -f "$bin_file"

    if [ "$rc" -eq 0 ]; then
        echo "FAIL [$name]: expected runtime trap, but exited 0"
        FAIL=$((FAIL + 1))
        rm -f "$err_file"
        return
    fi

    PASS=$((PASS + 1))
    rm -f "$err_file"
}

for f in tests/pass/*.lm; do
    [ -f "$f" ] || continue
    run_pass_test "$f" "$f" "$f" ""
    run_pass_test "$f" "$f" "$f" "--release"
done

for d in tests/pass/*/; do
    [ -d "$d" ] || continue
    src="${d}main.lm"
    [ -f "$src" ] || src="${d}mod.lm"
    run_pass_test "$d" "$d" "$src" ""
    run_pass_test "$d" "$d" "$src" "--release"
done

for f in tests/release/*.lm; do
    [ -f "$f" ] || continue
    run_pass_test "$f" "$f" "$f" "--release"
done

if [ "$SAN_MODE" != "--tsan" ]; then
for f in tests/fail/*.lm; do
    [ -f "$f" ] || continue
    run_fail_test "$f" "$f" "$f"
done

for d in tests/fail/*/; do
    [ -d "$d" ] || continue
    src="${d}main.lm"
    [ -f "$src" ] || src="${d}mod.lm"
    run_fail_test "$d" "$d" "$src"
done

for f in tests/trap/*.lm; do
    [ -f "$f" ] || continue
    run_trap_test "$f" "$f" "$f"
done
fi

run_lumen_test() {
    label="$1"
    shift
    out_file="/tmp/lumen_utest_out_$$.txt"
    # shellcheck disable=SC2086
    "$LUMEN" test "$@" $EXTRA_FLAGS >"$out_file" 2>&1
    rc=$?
    if [ "$rc" -ne 0 ]; then
        echo "FAIL [$label]: lumen test exited $rc"
        cat "$out_file"
        FAIL=$((FAIL + 1))
    else
        PASS=$((PASS + 1))
    fi
    rm -f "$out_file"
}

if [ -d tests/unit ]; then
    run_lumen_test "lumen test tests/unit" tests/unit
    run_lumen_test "lumen test --deterministic tests/unit" --deterministic --seed 42 tests/unit
    filter_out="/tmp/lumen_utest_out_$$.txt"
    # shellcheck disable=SC2086
    "$LUMEN" test tests/unit --filter unitCircleArea $EXTRA_FLAGS >"$filter_out" 2>&1
    rc=$?
    if [ "$rc" -ne 0 ] || ! grep -Fq "unitCircleArea" "$filter_out" || ! grep -Fq "1 passed, 0 failed" "$filter_out"; then
        echo "FAIL [lumen test --filter tests/unit]: exited $rc or unexpected filter output"
        cat "$filter_out"
        FAIL=$((FAIL + 1))
    else
        PASS=$((PASS + 1))
    fi
    rm -f "$filter_out"
fi

if [ -d std ]; then
    run_lumen_test "lumen test std" std
fi

if [ -d tests/det ]; then
    run_lumen_test "lumen test --deterministic tests/det" --deterministic --seed 42 tests/det
fi

if [ "$SAN_MODE" != "--tsan" ] && [ -f tests/tooling/run_tooling_tests.sh ]; then
    out_file="/tmp/lumen_tooling_out_$$.txt"
    bash tests/tooling/run_tooling_tests.sh "$LUMEN" >"$out_file" 2>&1
    rc=$?
    if [ "$rc" -ne 0 ]; then
        echo "FAIL [tooling fmt/doc/lsp]: exited $rc"
        cat "$out_file"
        FAIL=$((FAIL + 1))
    else
        PASS=$((PASS + 1))
    fi
    rm -f "$out_file"
fi

echo "=== Lumen Conformance Suite: $PASS passed, $FAIL failed ==="
[ "$FAIL" -eq 0 ]
