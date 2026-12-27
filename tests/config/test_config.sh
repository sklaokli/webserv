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

fixtures=tests/config/fixtures
fixture_width=0
if [ "$format" = compact ]; then
    for file in conf/*.conf "$fixtures"/valid/*.conf "$fixtures"/invalid/*.conf; do
        name=${file##*/}
        if [ "${#name}" -gt "$fixture_width" ]; then
            fixture_width=${#name}
        fi
    done
fi

passed=0
failed=0
ok_marker='[OK]'
ko_marker='[KO]'

print_comparison() {
    width=21
    if [ "${#2}" -gt "$width" ]; then
        width=${#2}
    fi
    printf '    %s %-*s  expected: %s\n%*sactual:   %s\n' \
        "$1" "$width" "$2" "$3" "$((width + 11))" '' "$4"
}

report() {
    result=$1
    label=$2
    expected=$3
    actual=${4:-'<missing>'}
    case_total=$((case_total + 1))
    if [ "$result" = OK ]; then
        passed=$((passed + 1))
        case_passed=$((case_passed + 1))
        marker=$ok_marker
    else
        failed=$((failed + 1))
        marker=$ko_marker
    fi

    if [ "$format" = details ]; then
        print_comparison "$marker" "$label" "$expected" "$actual"
    elif [ "$result" != OK ]; then
        case_failures="${case_failures}  ${ko_marker} ${label} (expected: ${expected}, actual: ${actual})
"
    fi
}

compare() {
    if [ "$2" = "$3" ]; then
        report OK "$@"
    else
        report KO "$@"
    fi
}

contains() {
    case $3 in
        *"$2"*) report OK "$@" ;;
        *)      report KO "$@" ;;
    esac
}

expected_diagnostic() {
    case $1 in
        server_name_duplicate_across_servers.conf) printf '%s' "Duplicate server_name 'example.com'" ;;
        server_name_case_duplicate.conf) printf '%s' "Duplicate server_name 'example.com'" ;;
        servers_unnamed_same_endpoint.conf) printf '%s' 'Duplicate unnamed server' ;;
        endpoint_conflict_listen_first.conf|endpoint_conflict_host_first.conf) printf '%s' 'Conflicting addresses' ;;
        endpoint_wildcard_conflict.conf) printf '%s' 'Conflicting wildcard and specific host on port 8080' ;;
        location_root_alias_conflict.conf) printf '%s' 'root and alias are mutually exclusive' ;;
        cgi_ext_dot_only.conf) printf '%s' 'Empty CGI extension' ;;
        cgi_ext_duplicate.conf) printf '%s' "Duplicate CGI extension '.py'" ;;
        cgi_ext_empty_handler.conf) printf '%s' 'Empty CGI handler' ;;
        root_duplicate.conf) printf '%s' "Duplicate directive 'root'" ;;
        root_empty.conf) printf '%s' 'Empty root' ;;
        index_with_slash.conf) printf '%s' "Invalid index filename 'sub/index.html'" ;;
        location_dotdot_segment.conf) printf '%s' "Location path must not contain '.' or '..' segments" ;;
        location_duplicate_trailing_slash.conf) printf '%s' "Duplicate location path '/uploads'" ;;
        location_extra_arg.conf) printf '%s' "Expected '{', found '/b'" ;;
        location_missing_path.conf) printf '%s' 'Missing location path' ;;
        location_nested_block.conf) printf '%s' "Unexpected block 'location' in location" ;;
        location_semicolon.conf) printf '%s' "Unknown directive 'location'" ;;
        server_name_duplicate_in_block.conf) printf '%s' "Duplicate server_name 'a'" ;;
        file_comments_only.conf) printf '%s' 'No server blocks found' ;;
        file_empty.conf) printf '%s' 'Configuration file is empty' ;;
        zero) printf '%s' 'Not a regular file' ;;
        upload_store_empty.conf|upload_store_missing.conf) printf '%s' 'Missing upload_store in location' ;;
        autoindex_invalid_value.conf) printf '%s' "Directive 'autoindex' must be 'on' or 'off'" ;;
        error_page_duplicate_code.conf) printf '%s' "Duplicate error_page status code '404'" ;;
        error_page_empty_uri.conf) printf '%s' 'Empty error_page URI' ;;
        error_page_invalid_status.conf) printf '%s' "Invalid HTTP error code '700'" ;;
        host_invalid_ipv4.conf) printf '%s' "Invalid host '256.0.0.1'" ;;
        location_relative_path.conf) printf '%s' "Location path must start with '/'" ;;
        allow_methods_duplicate.conf) printf '%s' "Duplicate HTTP method 'GET'" ;;
        allow_methods_unknown_method.conf) printf '%s' "Invalid HTTP method 'PATCH'" ;;
        listen_port_out_of_range.conf) printf '%s' "Invalid port '99999'" ;;
        listen_port_not_numeric.conf) printf '%s' "Invalid integer: 'abc'" ;;
        listen_port_zero.conf) printf '%s' "Invalid port '0'" ;;
        return_empty_url.conf) printf '%s' 'Empty redirect URL' ;;
        return_invalid_status.conf) printf '%s' "Invalid redirect status code '404'" ;;
        listen_missing_argument.conf) printf '%s' "Directive 'listen' requires 1 argument" ;;
        client_max_body_size_overflow.conf) printf '%s' 'Size value causes integer overflow' ;;
        syntax_null_in_comment.conf) printf '%s' 'Configuration error at 1:5: Invalid null byte' ;;
        syntax_quote_in_word.conf) printf '%s' 'Unexpected quote in unquoted value' ;;
        syntax_server_extra_arg.conf) printf '%s' "Expected '{', found 'foo'" ;;
        syntax_server_semicolon.conf) printf '%s' "Expected '{', found ';'" ;;
        syntax_stray_closing_brace.conf) printf '%s' "Expected 'server', found '}'" ;;
        root_extra_argument.conf) printf '%s' "Directive 'root' requires 1 argument" ;;
        syntax_unclosed_block.conf) printf '%s' "Reached end of file while expecting '}'" ;;
        syntax_unknown_block.conf) printf '%s' "Unknown block 'foo'" ;;
        syntax_unknown_directive.conf) printf '%s' "Unknown directive 'proxy_pass'" ;;
        syntax_unterminated_quote.conf) printf '%s' 'Configuration error at 2:8: Unterminated quoted value' ;;
    esac
}

location_value() {
    printf '%s\n' "$output" | awk -v path="$1" -v key="$2" '
        /^\[Server / { active = 0 }
        /^    Location: / {
            location = $0
            sub(/^    Location: /, "", location)
            active = (location == path)
        }
        BEGIN { prefix = "      " key ": " }
        active && index($0, prefix) == 1 {
            print substr($0, length(prefix) + 1)
            exit
        }
    '
}

use_memcheck() {
    case $1 in
        default.conf|eval.conf|location_inheritance.conf|syntax_unclosed_block.conf|server_name_duplicate_across_servers.conf)
            return 0 ;;
        *)
            return 1 ;;
    esac
}

run_fixture() {
    file=$1
    expected_exit=$2
    fixture=${file##*/}
    case_passed=0
    case_total=0
    case_failures=""
    if [ "$format" = details ]; then
        printf '%s\n  Input\n' "$fixture"
        if [ -r "$file" ]; then
            awk '{ printf "  %3d | %s\n", NR, $0 }
                 END { if (NR == 0) print "      | <empty file>" }' "$file"
        else
            printf '      | <input unavailable>\n'
        fi
        printf '  Checks\n'
    fi
    memchecked=0
    if [ -n "${RUNNER:-}" ] && use_memcheck "$fixture"; then
        memchecked=1
        if raw_output=$($RUNNER "$webserv" -t --debug "$file" 2>&1); then
            actual_exit=0
        else
            actual_exit=$?
        fi
    else
        if raw_output=$("$webserv" -t --debug "$file" 2>&1); then
            actual_exit=0
        else
            actual_exit=$?
        fi
    fi
    output=$(printf '%s\n' "$raw_output" |
        sed 's/^\[[^]]*\] .*\[\(DEBUG\|INFO\|ERROR\)\][^ ]* //')
    compare exit "$expected_exit" "$actual_exit"
    if [ "$actual_exit" -eq "$expected_exit" ]; then
        if [ "$expected_exit" -eq 1 ]; then
            expected=$(expected_diagnostic "$fixture")
            if [ -n "$expected" ]; then
                diagnostic=$(printf '%s\n' "$raw_output" |
                    sed -n 's/^\[[^]]*\] .*\[ERROR\][^ ]* //p')
                contains 'rejection reason' "$expected" "${diagnostic#"$file: "}"
            else
                report KO 'rejection reason' '<expected diagnostic entry>' '<missing>'
            fi
        else
            case $file in
                conf/default.conf)
                    compare 'loaded servers' 'Loaded 2 virtual server(s)' \
                        "$(printf '%s\n' "$output" | sed -n '/^Loaded .* virtual server(s)$/p')"
                    ;;
                conf/eval.conf)
                    compare 'loaded servers' 'Loaded 1 virtual server(s)' \
                        "$(printf '%s\n' "$output" | sed -n '/^Loaded .* virtual server(s)$/p')"
                    compare '/put_test alias' './www/put_dir' "$(location_value /put_test Alias)"
                    ;;
                */servers_shared_endpoint.conf)
                    compare 'first virtual host' '[Server 0] 127.0.0.1:8080 (default)' \
                        "$(printf '%s\n' "$output" | sed -n '/^\[Server 0\] /p')"
                    compare 'second virtual host' '[Server 1] 127.0.0.1:8080' \
                        "$(printf '%s\n' "$output" | sed -n '/^\[Server 1\] /p')"
                    ;;
                */location_inheritance.conf)
                    compare 'normalized endpoint' '[Server 0] 127.0.0.1:9000 (default)' \
                        "$(printf '%s\n' "$output" | sed -n '/^\[Server /p')"
                    compare '/defaults root' './site #1' "$(location_value /defaults Root)"
                    compare '/defaults body limit' '2048 bytes' \
                        "$(location_value /defaults 'Maximum body size')"
                    compare '/small index' ';' "$(location_value /small Index)"
                    compare '/small body limit' '0 bytes' \
                        "$(location_value /small 'Maximum body size')"
                    ;;
            esac
        fi
    fi

    if [ "$format" = details ] && [ "$actual_exit" -ne "$expected_exit" ]; then
        printf 'Remaining checks skipped because the exit status differed.\nWebserv output:\n'
        printf '%s\n' "${output:-'<no output>'}" | sed 's/^/  /'
    fi
    if [ "$memchecked" -eq 1 ]; then
        if [ "$actual_exit" -eq 42 ]; then
            report KO 'memory' 'no leaks' 'leaks detected (exit 42)'
        else
            report OK 'memory' 'no leaks' 'no leaks'
        fi
    fi
    if [ "$format" = details ]; then
        printf '\n'
    else
        if [ "$case_passed" -eq "$case_total" ]; then
            case_marker=$ok_marker
        else
            case_marker=$ko_marker
        fi
        printf '%-*s  %5s  %s\n' "$fixture_width" "$fixture" \
            "$case_passed/$case_total" "$case_marker"
        if [ -n "$case_failures" ]; then
            printf '%s' "$case_failures"
        fi
        if [ "$actual_exit" -eq 42 ]; then
            printf '%s\n' "$raw_output" | sed -n '/^==/p' | sed 's/^/  /'
        fi
    fi
}

printf '%s\n\n' '[webserv config]'
printf '%s\n' '[valid configs]'
for file in conf/*.conf "$fixtures"/valid/*.conf; do
    run_fixture "$file" 0
done
printf '\n%s\n' '[invalid configs]'
for file in "$fixtures"/invalid/*.conf; do
    run_fixture "$file" 1
done
run_fixture /dev/zero 1

printf '\n%s OK, %s KO\n' "$passed" "$failed"
test "$failed" -eq 0
