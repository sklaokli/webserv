import os
import sys

data = sys.stdin.buffer.read()
sys.stdout.buffer.write(b"Content-Type: application/octet-stream\n")
sys.stdout.buffer.write(
    ("X-Content-Length: " + os.environ.get("CONTENT_LENGTH", "") + "\n\n").encode()
)
sys.stdout.buffer.write(data)
