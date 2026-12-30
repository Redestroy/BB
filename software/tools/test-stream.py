#!/usr/bin/env python3
"""A small RTSP server for trying BB's stream camera without one: a ball that moves, as H.264 over TCP. Only programs on this
machine can reach it, one at a time.

  python3 test-stream.py 8654              # rtsp://127.0.0.1:8654/eye
  python3 test-stream.py 8654 ENCODER      # with another H.264 encoder than x264enc

Needs Python 3.6 or newer and gst-launch-1.0.
"""
import socket, subprocess, sys, threading

port = int(sys.argv[1])
encoder = sys.argv[2] if len(sys.argv) > 2 else "x264enc tune=zerolatency speed-preset=ultrafast key-int-max=30 bitrate=2000"
SDP = ("v=0\r\no=- 1 1 IN IP4 127.0.0.1\r\ns=test\r\nt=0 0\r\nm=video 0 RTP/AVP 96\r\nc=IN IP4 127.0.0.1\r\n"
       "a=rtpmap:96 H264/90000\r\na=fmtp:96 packetization-mode=1\r\na=control:track1\r\n")


def serve(client):
    udp, program, lock = None, None, threading.Lock()
    file = client.makefile("rb")

    def pump():
        while True:
            packet = udp.recv(65536)
            try:
                with lock:
                    client.sendall(b"$\0" + len(packet).to_bytes(2, "big") + packet)
            except OSError:
                return
    try:
        while True:
            first = file.read(1)
            if not first:
                return
            if first == b"$":  # RTCP from the client
                head = file.read(3)
                file.read(int.from_bytes(head[1:], "big"))
                continue
            words = (first + file.readline()).decode().split()
            fields = {}
            while True:
                line = file.readline().decode().strip()
                if not line:
                    break
                name, _, value = line.partition(":")
                fields[name.lower()] = value.strip()
            if not words:
                continue
            method, more, body = words[0], "", ""
            print(method, words[1], flush=True)
            if method == "OPTIONS":
                more = "Public: OPTIONS, DESCRIBE, SETUP, PLAY, TEARDOWN, GET_PARAMETER\r\n"
            elif method == "DESCRIBE":
                body = SDP
                more = "Content-Type: application/sdp\r\nContent-Base: " + words[1] + "/\r\n"
            elif method == "SETUP":
                more = "Transport: RTP/AVP/TCP;unicast;interleaved=0-1\r\nSession: 1\r\n"
            elif method in ("PLAY", "GET_PARAMETER", "TEARDOWN"):
                more = "Session: 1\r\n"
            with lock:
                client.sendall(("RTSP/1.0 200 OK\r\nCSeq: " + fields.get("cseq", "0") + "\r\n" + more +
                                ("Content-Length: %d\r\n" % len(body) if body else "") + "\r\n" + body).encode())
            if method == "PLAY" and program is None:
                udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
                udp.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 20)
                udp.bind(("127.0.0.1", 0))
                threading.Thread(target=pump, daemon=True).start()
                program = subprocess.Popen(("gst-launch-1.0 -q videotestsrc is-live=true pattern=ball ! "
                    "video/x-raw,width=1280,height=720,framerate=25/1,format=I420 ! " + encoder + " ! h264parse ! "
                    "rtph264pay pt=96 config-interval=1 mtu=1300 ! udpsink sync=false host=127.0.0.1 port=%d" % udp.getsockname()[1]).split())
            if method == "TEARDOWN":
                return
    finally:
        if program:
            program.terminate()
            program.wait()
        client.close()


server = socket.socket()
server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
server.bind(("127.0.0.1", port))
server.listen(2)
print("ready", flush=True)
while True:
    serve(server.accept()[0])
