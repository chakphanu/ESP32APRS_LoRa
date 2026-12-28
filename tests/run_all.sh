#!/bin/sh
# Runs the test suites on this computer and prints one line for each.
#   tests/run_all.sh               all of them
#   tests/run_all.sh syslog config only these
#   tests/run_all.sh -q [...]      only what has not passed, and the last line
#   JOBS=12 tests/run_all.sh       so many at the same time, 6 without it
# Exit code: 0 passed, 1 a suite failed, 2 a suite could not run, or files changed
# meanwhile, so that the result does not count. The output of a failed suite is kept.
set -eu
cd "$(dirname "$0")/.."

# One suite, called by xargs below: --one LOGS NAME
if [ "${1:-}" = --one ]; then
    logs=$2 name=$3 skip=
    script=tests/$name.sh
    [ "$name" != "${name#*/}" ] || script=tests/$name/run.sh
    shell=sh
    set --
    case $name in
    igate_debug) skip="opens a network port, run test.py by hand" ;;
    ppp) script=tests/ppp/check.py shell=python3 ;;
    ppp_uart)
        if [ -n "${PPP_OLD_CORE:-}" ] && [ -n "${PPP_NEW_CORE:-}" ]; then
            set -- "$PPP_OLD_CORE" "$PPP_NEW_CORE"
        else
            skip="needs PPP_OLD_CORE and PPP_NEW_CORE, the folders cores/esp32 of both Arduino cores"
        fi ;;
    esac
    if [ -n "$skip" ]; then
        echo "SKIP $name" >> "$logs/results"
        printf 'SKIP  %-26s %s\n' "$name" "$skip"
        exit 0
    fi
    log=$logs/$(echo "$name" | tr / _).log
    began=$(date +%s)
    code=0
    cannot=
    if [ ! -f "$script" ]; then
        cannot="there is no $script"
    elif [ ! -d .pio/libdeps/t_beam_s3_1w ] && grep -q '\.pio/libdeps' "$script"; then
        cannot="needs the libraries of: pio run -e t_beam_s3_1w"
    else
        if head -n 1 "$script" | grep -q bash; then shell=bash; fi
        # The address sanitizer finds a use after free. Not where the suite brings a sanitizer of its
        # own, and not where its stubs or its look at the symbols do not go with one.
        case $name in
        bus_i2c | ccs811_mode | config | ipc_stack | ppp_uart) ;;
        *) grep -q fsanitize "$script" || PATH=$logs/bin:$PATH ;;
        esac
        export ASAN_OPTIONS="${ASAN_OPTIONS:-detect_stack_use_after_return=1:detect_leaks=0}"
        timeout 900 "$shell" "$script" "$@" > "$log" 2>&1 < /dev/null || code=$?
    fi
    took=$(($(date +%s) - began))
    case $code in 126 | 127) cannot=$(tail -n 1 "$log" | cut -c 1-200) ;; esac
    if [ -n "$cannot" ]; then
        echo "ERROR $name" >> "$logs/results"
        printf 'ERROR %-26s could not run: %s\n' "$name" "$cannot"
        exit 0
    fi
    if [ "$code" = 0 ]; then
        echo "PASS $name" >> "$logs/results"
        [ -n "${QUIET:-}" ] || printf 'PASS  %-26s %3d s\n' "$name" "$took"
        exit 0
    fi
    echo "FAIL $name" >> "$logs/results"
    why=$(grep -aE 'error:|undefined reference|Assertion|Error:|FAILED' "$log" | head -n 4 || true)
    [ -n "$why" ] || why=$(tail -n 6 "$log")
    [ "$code" != 124 ] || why="It did not end within 900 s"
    why=$(printf '%s\n' "$why" | cut -c 1-200 | sed 's/^/      /')
    printf 'FAIL  %-26s %3d s, exit code %d\n%s\n' "$name" "$took" "$code" "$why"
    exit 0
fi

QUIET=
if [ "${1:-}" = -q ]; then
    QUIET=1
    shift
fi
export QUIET
named=$#

# A suite has run.sh, and some have more, such as tests/ax25/run-kiss.sh: "ax25/run-kiss".
[ $# != 0 ] || set -- $(ls -d tests/*/run.sh | sed 's|^tests/||; s|/run\.sh$||') igate_debug ppp
names=
for name in "$@"; do
    names="$names $name"
    for script in tests/"$name"/run?*.sh; do
        [ ! -f "$script" ] || names="$names $name/$(basename "$script" .sh)"
    done
done

# What the suites read. A list of the sums, to see that nobody changes it meanwhile.
sums() {
    find src include web lib lib_extra tools product tests docs platformio.ini README.md CHANGELOG.md \
        -type f ! -path '*/__pycache__/*' -exec cksum {} + 2> /dev/null | sort -k 3
}

logs=$(mktemp -d)
mkdir "$logs/bin"
for compiler in cc c++ gcc g++ clang clang++; do
    real=$(command -v "$compiler") || continue
    printf '#!/bin/sh\nexec "%s" -fsanitize=address -fno-omit-frame-pointer "$@"\n' "$real" > "$logs/bin/$compiler"
    chmod +x "$logs/bin/$compiler"
done
sums > "$logs/before"
: > "$logs/results"
trap 'rm -rf "$logs"; exit 130' INT TERM
began=$(date +%s)
printf '%s\n' $names | sort -u | xargs -P "${JOBS:-6}" -I NAME sh tests/run_all.sh --one "$logs" NAME

sums > "$logs/after"

count() { grep -c "^$1 " "$logs/results" || true; }
passed=$(count PASS) failed=$(count FAIL) skipped=$(count SKIP) errors=$(count ERROR)
code=0
if [ "$errors" != 0 ] || [ "$passed" = 0 ]; then code=2; fi
# Whoever asks for a suite by name wants it to run.
if [ "$named" != 0 ] && [ "$skipped" != 0 ]; then code=2; fi
echo "---"
if ! cmp -s "$logs/before" "$logs/after"; then
    code=2
    echo "Files changed while the suites ran, so run them again:"
    diff "$logs/before" "$logs/after" | sed -n 's/^[<>] [0-9]* [0-9]* /      /p' | sort -u | head -n 5
fi
[ "$failed" = 0 ] || code=1
echo "$passed passed, $failed failed, $errors could not run, $skipped skipped in $(($(date +%s) - began)) s"
if [ "$failed" != 0 ]; then
    echo "Output: $logs"
    echo "Again:  tests/run_all.sh$(sed -n 's/^FAIL / /p' "$logs/results" | sort | tr -d '\n')"
else
    rm -rf "$logs"
fi
exit "$code"
