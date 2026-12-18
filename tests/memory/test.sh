#!/bin/sh
set -eu

webserv=./webserv
format=compact
case ${1:-} in
    --compact|--named) shift ;;
    --details|--verbose) format=details; shift ;;
esac
if [ "$#" -gt 1 ]; then
    printf 'Usage: %s [--compact|--details] [webserv]\n' "$0" >&2
    exit 2
fi
webserv=${1:-$webserv}

if [ ! -x "$webserv" ]; then
    printf 'Cannot execute %s. Run make first.\n' "$webserv" >&2
    exit 2
fi

if ! command -v valgrind >/dev/null 2>&1; then
    printf 'valgrind not found. Install valgrind to run memory checks.\n' >&2
    exit 2
fi

passed=0
failed=0
width=26
ok_marker='[OK]'
ko_marker='[KO]'
if [ -t 1 ] && [ -z "${NO_COLOR:-}" ] && [ "${TERM:-}" != dumb ]; then
    ok_marker=$(printf '\033[32m[OK]\033[0m')
    ko_marker=$(printf '\033[31m[KO]\033[0m')
fi

run_case() {
    name=$1
    expected_exit=$2
    shift 2

    if output=$(valgrind --leak-check=full --show-leak-kinds=all \
        --errors-for-leak-kinds=all --error-exitcode=42 \
        "$webserv" "$@" 2>&1); then
        actual_exit=0
    else
        actual_exit=$?
    fi

    if [ "$actual_exit" -eq "$expected_exit" ]; then
        passed=$((passed + 1))
        if [ "$format" = details ]; then
            printf '%s\n  %s exit %s\n' "$name" "$ok_marker" "$actual_exit"
            printf '%s\n' "$output" | sed -n '/==.*HEAP SUMMARY/,/==.*ERROR SUMMARY/p' | sed 's/^/    /'
            printf '\n'
        else
            printf '%-*s  %s\n' "$width" "$name" "$ok_marker"
        fi
    else
        failed=$((failed + 1))
        printf '%-*s  %s  (expected exit %s, got %s)\n' \
            "$width" "$name" "$ko_marker" "$expected_exit" "$actual_exit"
        printf '%s\n\n' "$output" | sed 's/^/  /'
    fi
}

printf '%s\n\n' '[webserv memory]'
run_case default.conf               0 -t --debug conf/default.conf
run_case eval.conf                  0 -t --debug conf/eval.conf
run_case syntax_unclosed_block.conf 1 -t tests/config/invalid/syntax_unclosed_block.conf

printf '\n%s OK, %s KO\n' "$passed" "$failed"
test "$failed" -eq 0
