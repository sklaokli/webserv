#!/bin/sh
set -eu

webserv=$1
work_dir=$(mktemp -d)
trap 'rm -rf "$work_dir"' EXIT

run_config() {
	"$webserv" --debug "$1" > "$work_dir/output" 2>&1
}

expect_output() {
	if ! grep -Fq "$1" "$work_dir/output"; then
		cat "$work_dir/output" >&2
		printf 'Expected output containing %s\n' "$1" >&2
		exit 1
	fi
}

reject_config() {
	printf '%s\n' "$1" > "$work_dir/invalid.conf"
	if run_config "$work_dir/invalid.conf"; then
		printf 'Expected configuration to fail: %s\n' "$1" >&2
		exit 1
	fi
	expect_output "$2"
}

run_config conf/default.conf
expect_output 'Loaded 2 virtual server(s)'
run_config conf/eval.conf
expect_output 'Loaded 1 virtual server(s)'
expect_output 'Alias: ./www/put_dir'

cat > "$work_dir/valid.conf" <<'EOF'
server {
    location /defaults {}
    location /small { client_max_body_size 0; index ';'; }
    root './site #1';
    client_max_body_size 2K;
    listen localhost:9000;
    host 127.0.0.1;
}
EOF
run_config "$work_dir/valid.conf"
expect_output '127.0.0.1:9000 (default)'
expect_output 'Root: ./site #1'
expect_output 'Index: ;'
expect_output 'Maximum body size: 0 bytes'
expect_output 'Maximum body size: 2048 bytes'

reject_config 'server { listen localhost:9000; host 0.0.0.0; }' 'Conflicting addresses'
reject_config 'server { host 0.0.0.0; listen localhost:9000; }' 'Conflicting addresses'
reject_config 'server { server_name a; server_name a; }' "Duplicate server_name 'a'"
reject_config 'server { server_name a; } server { server_name a; }' "Duplicate server_name 'a'"
reject_config 'server { location / { upload_enable on; } }' 'Missing upload_store in location'
reject_config 'server { location / { upload_enable on; upload_store ""; } }' 'Missing upload_store in location'
reject_config 'server { location / { alias /somewhere; root /elsewhere; } }' 'root and alias are mutually exclusive'
reject_config 'server { client_max_body_size 999999999999999999999G; }' 'Size value causes integer overflow'
reject_config 'server {
  listen abc;
}' 'Configuration error at 2:3'
reject_config 'server {
  root "unclosed
}' 'Configuration error at 2:8: Unterminated quoted value'

printf 'Configuration checks passed\n'
