#!/bin/sh
printf 'Content-Type: text/plain\r\n\r\nshell-ok:%s' "$QUERY_STRING"
