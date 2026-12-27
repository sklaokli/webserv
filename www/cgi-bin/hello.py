#!/usr/bin/env python3
import os

method = os.environ.get("REQUEST_METHOD", "")
query = os.environ.get("QUERY_STRING", "")

print("Content-Type: text/plain; charset=utf-8\r")
print("\r")
print(f"Hello from Python CGI (method={method}, query={query})")
