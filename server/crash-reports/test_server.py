import http.client
import json
import tempfile
import threading
import unittest
import uuid
from pathlib import Path

import server


def make_report(**changes: object) -> dict:
    return {
        "format": 1,
        "id": str(uuid.uuid4()),
        "version": "0.2.0",
        "system": "Linux, 64 bit",
        "seconds": 12,
        "reason": "SIGSEGV",
        "message": "",
        "stack": ["SYNTRA(+0x1234)", "libc.so.6(abort+0xdf)"],
    } | changes


class ServerTests(unittest.TestCase):
    def setUp(self) -> None:
        self.directory = tempfile.TemporaryDirectory()
        self.folder = Path(self.directory.name) / "reports"
        self.server = server.create_server(("127.0.0.1", 0), self.folder)
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def tearDown(self) -> None:
        self.server.shutdown()
        self.server.server_close()
        self.directory.cleanup()

    def post(self, body: object, path: str = "/v1/crash", **headers: str) -> int:
        connection = http.client.HTTPConnection("127.0.0.1", self.server.server_port, timeout=5)
        data = body if isinstance(body, bytes) else json.dumps(body).encode()
        connection.request("POST", path, data, {"Content-Type": "application/json"} | headers)
        status = connection.getresponse().status
        connection.close()
        return status

    def count(self) -> int:
        return len(list(self.folder.rglob("*.json")))

    def test_stores_a_report_once(self) -> None:
        report = make_report()
        self.assertEqual(self.post(report), 204)
        self.assertEqual(self.post(report), 204)
        self.assertEqual(self.count(), 1)

    def test_refuses_everything_else(self) -> None:
        bodies = [
            b"hello",
            b"\xff\xfe",
            [],
            make_report(extra="file"),
            make_report(format=True),
            make_report(id="../../etc/passwd"),
            make_report(version="0.2.0/.."),
            make_report(reason="hello"),
            make_report(stack=[]),
        ]
        for body in bodies:
            with self.subTest(body=body), self.assertRaises(server.InvalidReport):
                server.check_report(body if isinstance(body, bytes) else json.dumps(body).encode())
        for stack in (["libc.so.6(+0x1)"], ["SYNTRA\n<script>"], ["SYNTRA"] * 65, [1]):
            with self.subTest(stack=stack), self.assertRaises(server.InvalidReport):
                server.check_report(json.dumps(make_report(stack=stack)).encode())
        self.assertEqual(self.post(b"hello"), 422)
        self.assertEqual(self.post(make_report(), path="/"), 404)
        self.assertEqual(self.post(b"x" * (server.MAX_BODY + 1)), 413)
        self.assertEqual(self.count(), 0)

    def test_limits_one_sender(self) -> None:
        statuses = [self.post(make_report()) for _ in range(server.REPORTS_PER_HOUR + 1)]
        self.assertEqual(statuses, [204] * server.REPORTS_PER_HOUR + [429])

    def test_limits_one_problem(self) -> None:
        storage = server.Storage(self.folder)
        for _ in range(server.MAX_PER_PROBLEM + 5):
            self.assertTrue(storage.store(make_report()))
        self.assertEqual(self.count(), server.MAX_PER_PROBLEM)


if __name__ == "__main__":
    unittest.main()
