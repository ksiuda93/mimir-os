"""MimirOS USB voice bridge. Local echo unless explicitly started with --ai."""
import argparse
import array
import base64
import getpass
import io
import json
import os
import struct
import sys
import time
import urllib.request
import wave
import zlib

HEADER = struct.Struct("<4sIII")
REPLY_CHUNK = 512


def wav(pcm, rate=16000):
    buf = io.BytesIO()
    with wave.open(buf, "wb") as w:
        w.setparams((1, 2, rate, 0, "NONE", "NONE"))
        w.writeframes(pcm)
    return buf.getvalue()


def convert(data):
    with wave.open(io.BytesIO(data), "rb") as w:
        rate = w.getframerate()
        if w.getnchannels() != 1 or w.getsampwidth() != 2 or not 8000 <= rate <= 48000:
            raise ValueError("Invalid WAV format")
        samples = array.array("h", w.readframes(rate * 20))
    if not samples or sys.byteorder != "little":
        raise ValueError("Invalid audio")
    out = array.array("h")
    for i in range(len(samples) * 16000 // rate):
        j, rem = divmod(i * rate, 16000)
        following = samples[min(j + 1, len(samples) - 1)]
        out.append((samples[j] * (16000 - rem) + following * rem) // 16000)
    return out.tobytes()


def answer(pcm, key):
    payload = dict(model="gpt-audio-1.5", modalities=["text", "audio"],
                   audio=dict(voice="alloy", format="wav"), store=False,
                   messages=[
                       dict(role="system", content="You are Mimir. Reply in spoken Polish in at most two short sentences. Do not claim to control devices."),
                       dict(role="user", content=[dict(type="input_audio", input_audio=dict(
                           format="wav", data=base64.b64encode(wav(pcm)).decode()))])])
    req = urllib.request.Request("https://api.openai.com/v1/chat/completions",
                                 data=json.dumps(payload).encode(),
                                 headers={"Authorization": "Bearer " + key, "Content-Type": "application/json"})
    with urllib.request.urlopen(req, timeout=30) as response:
        result = json.loads(response.read(8000000))
    return convert(base64.b64decode(result["choices"][0]["message"]["audio"]["data"], validate=True))


def read_exact(port, size):
    end = time.monotonic() + 8
    buf = bytearray()
    while len(buf) < size:
        if time.monotonic() >= end:
            raise TimeoutError()
        block = port.read(min(4096, size - len(buf)))
        buf.extend(block)
    return bytes(buf)


def write_reply(port, data):
    for offset in range(0, len(data), REPLY_CHUNK):
        chunk = data[offset:offset + REPLY_CHUNK]
        if port.write(chunk) != len(chunk):
            raise IOError("Incomplete USB reply write")
        if offset + len(chunk) < len(data):
            # Match the firmware's 512-byte, one-tick receive loop.
            time.sleep(0.001)


def turn(port, respond):
    sync = b""
    while sync != b"MIQ4":
        sync = (sync + port.read(1))[-4:]
    ident, size, crc = struct.unpack("<III", read_exact(port, 12))
    if not 9600 <= size <= 384000 or size % 2:
        return
    port.write(struct.pack("<4sI", b"MIA4", ident))
    try:
        pcm = read_exact(port, size)
        if zlib.crc32(pcm) != crc:
            raise ValueError("CRC mismatch")
        reply = respond(pcm)
        if not 0 < len(reply) <= 640000 or len(reply) % 2:
            raise ValueError("Invalid reply")
    except Exception as exc:
        print("Turn failed:", type(exc).__name__, getattr(exc, "code", ""), flush=True)
        reply = b""
    write_reply(port, HEADER.pack(b"MIR4", ident, len(reply), zlib.crc32(reply)) + reply)
    print("Reply sent:", len(reply) // 32, "ms", flush=True)


def main():
    import serial
    from serial.tools.list_ports import comports
    parser = argparse.ArgumentParser()
    parser.add_argument("--ai", action="store_true", help="Send held speech to the paid OpenAI API")
    parser.add_argument("--port")
    args = parser.parse_args()
    ports = [p.device for p in comports() if (p.vid, p.pid) == (0x303a, 0x1001)]
    if not args.port and len(ports) != 1:
        parser.error("Connect one BOX-3 or specify --port")
    if args.ai:
        print("AI-generated speech. Held audio goes to OpenAI. API charges apply.")
        key = os.getenv("OPENAI_API_KEY") or getpass.getpass("OpenAI API key: ")
        if not key:
            parser.error("Missing key")
        def respond(data):
            return answer(data, key)
    else:
        print("Offline echo. No network.")
        def respond(data):
            return data
    with serial.Serial(args.port or ports[0], 115200, timeout=.2, write_timeout=10) as port:
        print("Hold bottom right until the red bar appears. Release to send.", flush=True)
        while True:
            try:
                turn(port, respond)
            except TimeoutError:
                print("USB timeout, waiting for next turn.")


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
