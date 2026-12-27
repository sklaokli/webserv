#!/usr/bin/env python3
import os
import sys

sys.stdout.write("Content-Type: text/plain\r\n\r\n")
chunk = "A" * 65536
try:
    for _ in range(300):
        sys.stdout.write(chunk)
    sys.stdout.flush()
except BrokenPipeError:
    os._exit(0)
