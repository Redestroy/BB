#!/usr/bin/env python3
"""Turns speech into text for BB, on a computer with a faster processor than the Jetson's. It needs no graphics card.

    python bb-speech.py MODEL_FOLDER [--host ADDRESS] [--port 8772] [--allow ADDRESS] [--threads 4]

MODEL_FOLDER holds a Parakeet TDT model for sherpa-onnx. software/voice/README.md in the BB repository explains how to get
it. The sound stays in memory: this writes neither sound nor text anywhere.

    GET  /v1/models                 {"data": [{"id": "parakeet-tdt-0.6b-v2"}]}
    POST /v1/audio/transcriptions   {"model": ..., "input_audio": {"data": "<a wav file in base64>", "format": "wav"}}
                                    answered with {"text": ...}, as OpenRouter does
"""
import argparse
import base64
import http.server
import io
import json
import os
import sys
import threading
import time
import wave

import numpy
import sherpa_onnx

MODEL = "parakeet-tdt-0.6b-v2"
MAX_BODY = 16 * 1024 * 1024  # bytes; 60 s at 48000 samples a second is half of it
MAX_SECONDS = 60


class Recognizer:
    def __init__(self, folder, threads):
        def file(part):
            for name in (part + ".int8.onnx", part + ".onnx"):
                if os.path.exists(os.path.join(folder, name)):
                    return os.path.join(folder, name)
            raise SystemExit(f"no {part}.int8.onnx in {folder}")

        self.recognizer = sherpa_onnx.OfflineRecognizer.from_transducer(
            encoder=file("encoder"), decoder=file("decoder"), joiner=file("joiner"),
            tokens=os.path.join(folder, "tokens.txt"), num_threads=threads, model_type="nemo_transducer")
        self.lock = threading.Lock()  # one at a time, each with all the threads

    def text(self, wav):
        """Raises ValueError for sound that it cannot use."""
        try:
            with wave.open(io.BytesIO(wav)) as file:
                if file.getsampwidth() != 2 or file.getnchannels() != 1:
                    raise ValueError("the wav file must have one channel of 16-bit samples")
                rate = file.getframerate()
                if not 8000 <= rate <= 192000 or file.getnframes() > MAX_SECONDS * rate:
                    raise ValueError(f"the wav file must have 8000 to 192000 samples a second and at most {MAX_SECONDS} s")
                samples = numpy.frombuffer(file.readframes(file.getnframes()), dtype="<i2")
        except (wave.Error, EOFError) as error:
            raise ValueError(f"not a wav file: {error}") from None
        if len(samples) < rate // 10:  # too short for the model
            return "", len(samples) / rate
        with self.lock:
            stream = self.recognizer.create_stream()
            stream.accept_waveform(rate, samples.astype(numpy.float32) / 32768)
            self.recognizer.decode_stream(stream)
            return stream.result.text.strip(), len(samples) / rate


class Handler(http.server.BaseHTTPRequestHandler):
    recognizer = None
    allowed = None
    timeout = 20  # s without anything from the other side

    def answer(self, status, content):
        data = json.dumps(content).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def refuse(self, status, message):
        self.close_connection = True  # what follows may be the rest of a request that was not read
        self.answer(status, {"error": {"message": message}})

    def welcome(self):
        if self.allowed and self.client_address[0] not in self.allowed:
            self.refuse(403, "this address may not use the server")
            return False
        return True

    def do_GET(self):
        if not self.welcome():
            return
        if self.path != "/v1/models":
            self.refuse(404, "there is no such page")
            return
        self.answer(200, {"object": "list", "data": [{"id": MODEL, "object": "model"}]})

    def do_POST(self):
        if not self.welcome():
            return
        if self.path != "/v1/audio/transcriptions":
            self.refuse(404, "there is no such page")
            return
        size = self.headers.get("Content-Length", "")
        if not size.isdecimal() or int(size) > MAX_BODY:
            self.refuse(413, f"the request needs a length of at most {MAX_BODY} bytes")
            return
        body = self.rfile.read(int(size))
        try:
            request = json.loads(body)
            if request["model"] != MODEL:
                raise ValueError("there is only the model " + MODEL)
            wav = base64.b64decode(request["input_audio"]["data"], validate=True)
            start = time.monotonic()
            text, seconds = self.recognizer.text(wav)
        except (KeyError, TypeError, ValueError) as error:
            self.refuse(400, f"cannot use the request: {error}")
            return
        self.log_message("%s", f"{seconds:.1f} s of sound in {time.monotonic() - start:.2f} s")
        self.answer(200, {"text": text})


def main():
    parser = argparse.ArgumentParser(description="Turns speech into text for BB.")
    parser.add_argument("model", help="the folder with the Parakeet model")
    parser.add_argument("--host", default="127.0.0.1", help="the address to listen on; 0.0.0.0 for the network")
    parser.add_argument("--port", type=int, default=8772)
    parser.add_argument("--allow", action="append", metavar="ADDRESS",
                        help="answer only this address, such as BB's; can be given several times")
    parser.add_argument("--threads", type=int, default=4)
    options = parser.parse_args()
    if options.host not in ("127.0.0.1", "localhost") and not options.allow:
        parser.error("on the network, name the addresses that may use it with --allow")
    Handler.recognizer = Recognizer(options.model, options.threads)
    Handler.allowed = options.allow
    server = http.server.ThreadingHTTPServer((options.host, options.port), Handler)
    print(f"ready on {options.host}:{options.port}", file=sys.stderr, flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
