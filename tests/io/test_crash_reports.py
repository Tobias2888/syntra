import argparse
import json
import os
import subprocess
import tempfile
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path


def start_receiver(reports: list[dict]) -> ThreadingHTTPServer:
    """Stands in for the crash report server (Crashdesk, github.com/Tobias2888/crashdesk): keeps what it gets."""

    class Handler(BaseHTTPRequestHandler):
        def do_POST(self) -> None:
            body = self.rfile.read(int(self.headers.get("Content-Length", "0")))
            if self.path == "/v1/apps/test-app-key-123456/crash" and self.headers.get_content_type() == "application/json":
                reports.append(json.loads(body))
                self.send_response(204)
            else:
                self.send_response(404)
            self.send_header("Content-Length", "0")
            self.end_headers()

        def log_message(self, text: str, *values: object) -> None:
            pass

    receiver = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    threading.Thread(target=receiver.serve_forever, daemon=True).start()
    return receiver


def run(tests: str, tag: str, **variables: str) -> int:
    return subprocess.run([tests, tag], env=os.environ | variables, capture_output=True, timeout=60).returncode


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--tests", required=True)
    tests = parser.parse_args().tests
    reports: list[dict] = []
    with tempfile.TemporaryDirectory() as directory:
        receiver = start_receiver(reports)
        url = f"http://127.0.0.1:{receiver.server_port}/v1/apps/test-app-key-123456/crash"
        for kind in ("signal", "exception"):
            session = Path(directory) / kind / "left"
            session.mkdir(parents=True)
            capture = session / "crash.txt"
            assert run(tests, "[.crash-helper]", SYNTRA_TEST_CRASH_FILE=str(capture), SYNTRA_TEST_CRASH=kind) != 0
            assert "== crash ==" in capture.read_text(), capture.read_text()
            assert run(tests, "[.crash-sender]", SYNTRA_TEST_SESSION=str(session), SYNTRA_TEST_REPORT_URL=url) == 0
        receiver.shutdown()
    reasons = {report["reason"]: report for report in reports}
    assert set(reasons) == {"SIGSEGV", "exception"}, reasons
    assert reasons["exception"]["message"] == "test exception"
    assert str(Path.home()) not in json.dumps(reports)


if __name__ == "__main__":
    main()
