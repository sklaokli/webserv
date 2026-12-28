#!/bin/sh
set -eu

suite=""
mode=""
while [ "$#" -gt 0 ]; do
    case $1 in
        --suite)
            shift
            suite=${1:?missing suite name}
            shift
            ;;
        --compact|--named|--details|--verbose)
            mode=$1
            shift
            ;;
        *)
            break
            ;;
    esac
done

webserv=${1:-./webserv}
obj_dir=${2:-build}
valgrind_cmd=${VALGRIND:-valgrind -q --leak-check=full --show-leak-kinds=all --errors-for-leak-kinds=all --error-exitcode=42}

exec_suite() {
    case $1 in
        config)
            env RUNNER="$valgrind_cmd" sh tests/config/test_config.sh ${mode:+"$mode"} "$webserv"
            ;;
        parser)
            $valgrind_cmd "./${obj_dir}/test_parser" ${mode:+"$mode"}
            ;;
        router)
            $valgrind_cmd "./${obj_dir}/test_router" ${mode:+"$mode"}
            ;;
        upload)
            $valgrind_cmd "./${obj_dir}/test_upload" ${mode:+"$mode"}
            ;;
        cgi)
            $valgrind_cmd --child-silent-after-fork=yes "./${obj_dir}/test_cgi" ${mode:+"$mode"}
            ;;
        poller)
            $valgrind_cmd "./${obj_dir}/test_poller" ${mode:+"$mode"}
            ;;
        connection)
            $valgrind_cmd "./${obj_dir}/test_connection" ${mode:+"$mode"}
            ;;
        server-e2e)
            python3 tests/server/test_server.py ${mode:+"$mode"} "$webserv"
            ;;
        server|server-valgrind)
            python3 tests/server/test_server.py --valgrind ${mode:+"$mode"} "$webserv"
            ;;
        *)
            printf 'Unknown test suite: %s\n' "$1" >&2
            return 2
            ;;
    esac
}

if [ -n "$suite" ]; then
    exec_suite "$suite"
    exit $?
fi

tmp_out=$(mktemp)
trap 'rm -f "$tmp_out"' EXIT INT TERM

total_ok=0
total_ko=0
suites_passed=0
suites_total=0
summary_lines=""

run_suite() {
    suite_name=$1

    suites_total=$((suites_total + 1))
    set +e
    exec_suite "$suite_name" >"$tmp_out" 2>&1
    rc=$?
    set -e

    cat "$tmp_out"
    printf '\n'

    counts=$(grep -E '^[0-9]+ OK, [0-9]+ KO$' "$tmp_out" | tail -n 1 || true)
    if [ -n "$counts" ]; then
        ok=$(printf '%s\n' "$counts" | awk '{print $1}')
        ko=$(printf '%s\n' "$counts" | awk '{print $3}')
    else
        ok=0
        ko=1
    fi

    total_ok=$((total_ok + ok))
    total_ko=$((total_ko + ko))

    if [ "$rc" -eq 0 ] && [ "$ko" -eq 0 ]; then
        suites_passed=$((suites_passed + 1))
        status="[OK]"
    elif [ "$rc" -eq 42 ]; then
        status="[KO] (valgrind)"
    else
        status="[KO] (exit $rc)"
    fi

    line=$(printf '%-12s %3d OK, %2d KO  %s' "$suite_name" "$ok" "$ko" "$status")
    summary_lines="${summary_lines}${line}
"
}

for name in config parser router upload cgi poller connection server; do
    run_suite "$name"
done

printf '[webserv summary]\n\n'
printf '%s\n' "$summary_lines"
printf 'Total: %d OK, %d KO (%d/%d suites passed)\n' \
    "$total_ok" "$total_ko" "$suites_passed" "$suites_total"

test "$suites_passed" -eq "$suites_total" && test "$total_ko" -eq 0
