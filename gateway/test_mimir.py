import io
import struct
import unittest
import zlib
from unittest.mock import Mock, patch
import base64
import json
import mimir


class Tests(unittest.TestCase):
    def test_roundtrip(self):
        data = bytes(range(256)) * 100
        for bad in (False, True):
            crc = zlib.crc32(data)
            stream = io.BytesIO(b"log" + mimir.HEADER.pack(b"MIQ4", 42, len(data), crc ^ bad) + data)
            port = Mock()
            port.read.side_effect = lambda n: stream.read(min(n, 37))
            respond = Mock(return_value=data)
            mimir.turn(port, respond)
            self.assertEqual(port.write.call_args_list[0].args[0], struct.pack("<4sI", b"MIA4", 42))
            result = b"" if bad else data
            self.assertEqual(port.write.call_args.args[0], mimir.HEADER.pack(b"MIR4", 42, len(result), zlib.crc32(result)) + result)
            self.assertEqual(respond.call_count, int(not bad))

    @patch("urllib.request.urlopen")
    def test_ai(self, request):
        audio = base64.b64encode(mimir.wav(bytes(48000), 24000)).decode()
        request.return_value = io.BytesIO(json.dumps({"choices":[{"message":{"audio":{"data":audio}}}]}).encode())
        self.assertEqual(len(mimir.answer(bytes(16000), "test")), 32000)
        body = json.loads(request.call_args.args[0].data)
        self.assertFalse(body["store"])
        self.assertEqual(body["audio"]["format"], "wav")
