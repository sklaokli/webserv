#!/bin/bash
printf "Content-Type: text/plain; charset=utf-8\r\n\r\n"
printf "Hello from Shell CGI (method=%s, query=%s)\n" "${REQUEST_METHOD:-}" "${QUERY_STRING:-}"
