import os
import sys

sys.stdout.write("Status: 201 Created\r\n")
sys.stdout.write("Content-Type: text/plain\r\n")
sys.stdout.write("Set-Cookie: a=1\r\n")
sys.stdout.write("Set-Cookie: b=2\r\n")
sys.stdout.write("X-Custom: hello\r\n")
sys.stdout.write("\r\n")
sys.stdout.write(
    "method=" + os.environ.get("REQUEST_METHOD", "")
    + "\nquery=" + os.environ.get("QUERY_STRING", "")
    + "\ntoken=" + os.environ.get("HTTP_X_TOKEN", "")
    + "\nremote=" + os.environ.get("REMOTE_ADDR", "")
    + "\nport=" + os.environ.get("SERVER_PORT", "")
)
