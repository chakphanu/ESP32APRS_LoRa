#!/bin/sh
# Runs the test suites on this computer and prints one line for each.
#   tests/run_all.sh               all of them
#   tests/run_all.sh syslog config only these
#   JOBS=12 tests/run_all.sh       so many at the same time, 6 without it
# The exit code is 0 only if none failed. The output of a failed suite is kept.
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
        echo SKIP >> "$logs/results"
        printf 'SKIP  %-26s %s\n' "$name" "$skip"
        exit 0
    fi
    log=$logs/$(echo "$name" | tr / _).log
    began=$(date +%s)
    code=0
    if [ ! -f "$script" ]; then
        echo "There is no $script" > "$log"
        code=1
    else
        if head -n 1 "$script" | grep -q bash; then shell=bash; fi
        timeout 900 "$shell" "$script" "$@" > "$log" 2>&1 < /dev/null || code=$?
    fi
    took=$(($(date +%s) - began))
    if [ "$code" = 0 ]; then
        echo PASS >> "$logs/results"
        printf 'PASS  %-26s %3d s\n' "$name" "$took"
        exit 0
    fi
    echo FAIL >> "$logs/results"
    why=$(grep -aE 'error:|undefined reference|Assertion|Error:|FAILED|There is no' "$log" | head -n 4 || true)
    [ -n "$why" ] || why=$(tail -n 6 "$log")
    [ "$code" != 124 ] || why="It did not end within 900 s"
    why=$(printf '%s\n' "$why" | cut -c 1-200 | sed 's/^/      /')
    printf 'FAIL  %-26s %3d s, exit code %d\n%s\n' "$name" "$took" "$code" "$why"
    exit 0
fi

# A suite has run.sh, and some have more, such as tests/ax25/run-kiss.sh: "ax25/run-kiss".
[ $# != 0 ] || set -- $(ls -d tests/*/run.sh | sed 's|^tests/||; s|/run\.sh$||') igate_debug ppp
names=
for name in "$@"; do
    names="$names $name"
    for script in tests/"$name"/run?*.sh; do
        [ ! -f "$script" ] || names="$names $name/$(basename "$script" .sh)"
    done
done

logs=$(mktemp -d)
: > "$logs/results"
trap 'rm -rf "$logs"; exit 130' INT TERM
began=$(date +%s)
printf '%s\n' $names | sort -u | xargs -P "${JOBS:-6}" -I NAME sh tests/run_all.sh --one "$logs" NAME

count() { grep -c "$1" "$logs/results" || true; }
passed=$(count PASS) failed=$(count FAIL) skipped=$(count SKIP)
echo "---"
echo "$passed passed, $failed failed, $skipped skipped in $(($(date +%s) - began)) s"
if [ "$failed" != 0 ]; then
    echo "Output of the suites: $logs"
    exit 1
fi
rm -rf "$logs"
[ "$passed" != 0 ]
