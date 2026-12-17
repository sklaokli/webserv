import sys

with open("sibling.txt", "r") as handle:
    content = handle.read().strip()

sys.stdout.write("Content-Type: text/plain\r\n\r\n" + content)
