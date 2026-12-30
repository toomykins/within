# dmitext.py <dir>: the text each .dmi in the folder carries, by name
import os
import struct
import sys
import zlib

for name in sorted(os.listdir(sys.argv[1])):
    data = open(os.path.join(sys.argv[1], name), "rb").read()
    at, text = 8, ""
    while at < len(data):
        size, kind = struct.unpack(">I4s", data[at:at + 8])
        if kind == b"zTXt":
            text = zlib.decompress(data[at + 8:at + 8 + size].split(b"\0", 1)[1][1:]).decode("latin1")
        at += 12 + size
    print("== " + name)
    print(text, end="")
