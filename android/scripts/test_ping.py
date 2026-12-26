"""Runs the given test program against a local responder that answers one RakNet unconnected ping format."""
import socket
import struct
import subprocess
import sys
from pathlib import Path
import threading

MAGIC = bytes.fromhex("00ffff00fefefefefdfdfdfd12345678")
sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
sock.bind(("127.0.0.1", 0))


def serve():
    while True:
        data, peer = sock.recvfrom(2048)
        if len(data) == 33 and data[0] in (1, 2) and data[9:25] == MAGIC:
            text = b"MCPE;JavaUI test;800;1.26.71;3;20;1;World;Survival;1;19132;19133;"
            sock.sendto(b"\x1c" + data[1:9] + bytes(8) + MAGIC + struct.pack(">H", len(text)) + text, peer)


threading.Thread(target=serve, daemon=True).start()
sys.exit(subprocess.call([str(Path(sys.argv[1]).resolve()), *sys.argv[2:], str(sock.getsockname()[1])]))
