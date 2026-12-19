import argparse
import json
import os
import subprocess
import sys
import tempfile
import threading
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "server" / "crash-reports"))
sys.dont_write_bytecode = True
import server


def run(tests: str, tag: str, **variables: str) -> int:
    return subprocess.run([tests, tag], env=os.environ | variables, capture_output=True, timeout=60).returncode


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--tests", required=True)
    tests = parser.parse_args().tests
    with tempfile.TemporaryDirectory() as directory:
        stored = Path(directory) / "stored"
        receiver = server.create_server(("127.0.0.1", 0), stored)
        threading.Thread(target=receiver.serve_forever, daemon=True).start()
        url = f"http://127.0.0.1:{receiver.server_port}/v1/crash"
        for kind in ("signal", "exception"):
            session = Path(directory) / kind / "left"
            session.mkdir(parents=True)
            capture = session / "crash.txt"
            assert run(tests, "[.crash-helper]", SYNTRA_TEST_CRASH_FILE=str(capture), SYNTRA_TEST_CRASH=kind) != 0
            assert "== crash ==" in capture.read_text(), capture.read_text()
            assert run(tests, "[.crash-sender]", SYNTRA_TEST_SESSION=str(session), SYNTRA_TEST_REPORT_URL=url) == 0
        reports = [json.loads(file.read_text()) for file in stored.rglob("*.json")]
        receiver.shutdown()
    reasons = {report["reason"]: report for report in reports}
    assert set(reasons) == {"SIGSEGV", "exception"}, reasons
    assert reasons["exception"]["message"] == "test exception"
    assert str(Path.home()) not in json.dumps(reports)


if __name__ == "__main__":
    main()
