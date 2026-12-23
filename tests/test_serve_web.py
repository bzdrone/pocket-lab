"""Tests for scripts/serve_web.py. Run: python -m unittest tests/test_serve_web.py"""

import pathlib
import socket
import sys
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent / "scripts"))
import serve_web  # noqa: E402


class ChoosePortTest(unittest.TestCase):
    def listen(self):
        server = socket.create_server(("127.0.0.1", 0))
        self.addCleanup(server.close)
        return server

    def test_takes_the_first_free_port(self):
        first, second = self.listen(), self.listen()
        ports = [first.getsockname()[1], second.getsockname()[1]]
        self.assertIsNone(serve_web.choose_port(ports))
        second.close()
        self.assertEqual(serve_web.choose_port(ports), ports[1])
        first.close()
        self.assertEqual(serve_web.choose_port(ports), ports[0])


if __name__ == "__main__":
    unittest.main()
