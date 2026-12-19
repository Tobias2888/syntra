import argparse
import hashlib
import json
import os
import re
import signal
import sys
import threading
import time
import uuid
from collections import Counter, OrderedDict
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

MAX_BODY = 32 * 1024
MAX_FRAMES = 64
MAX_PER_PROBLEM = 50
MAX_PROBLEMS = 2000
REPORTS_PER_HOUR = 10
MAX_ADDRESSES = 10000
TIMEOUT_SECONDS = 10

FIELDS = {"format", "id", "version", "system", "seconds", "reason", "message", "stack"}
VERSION = re.compile(r"\d{1,3}\.\d{1,3}\.\d{1,3}")
REASON = re.compile(r"SIG[A-Z]{2,6}|0x[0-9a-f]{8}|exception|terminate|signal")
FRAME = re.compile(r"[\w .+\-~:<>,*&()\[\]/@$]{1,300}")


class InvalidReport(ValueError):
    pass


def read_text(report: dict, name: str, limit: int) -> str:
    value = report[name]
    if not isinstance(value, str) or len(value) > limit:
        raise InvalidReport(name)
    return "".join(character if character.isprintable() else " " for character in value)


def check_report(body: bytes) -> dict:
    try:
        report = json.loads(body.decode("utf-8"))
    except (UnicodeDecodeError, ValueError, RecursionError) as error:
        raise InvalidReport("json") from error
    if not isinstance(report, dict) or set(report) != FIELDS:
        raise InvalidReport("fields")
    if type(report["format"]) is not int or report["format"] != 1:
        raise InvalidReport("format")
    if type(report["seconds"]) is not int or not 0 <= report["seconds"] <= 366 * 86400:
        raise InvalidReport("seconds")

    try:
        report_id = str(uuid.UUID(read_text(report, "id", 36)))
    except ValueError as error:
        raise InvalidReport("id") from error

    version = read_text(report, "version", 11)
    reason = read_text(report, "reason", 16)
    stack = report["stack"]
    if not VERSION.fullmatch(version) or not REASON.fullmatch(reason):
        raise InvalidReport("version or reason")
    if not isinstance(stack, list) or not 1 <= len(stack) <= MAX_FRAMES:
        raise InvalidReport("stack")
    if not all(isinstance(frame, str) and FRAME.fullmatch(frame) for frame in stack):
        raise InvalidReport("frame")
    if not any("syntra" in frame.lower() for frame in stack):
        raise InvalidReport("no frame of SYNTRA")

    return {
        "format": 1,
        "id": report_id,
        "version": version,
        "system": read_text(report, "system", 300),
        "seconds": report["seconds"],
        "reason": reason,
        "message": read_text(report, "message", 300),
        "stack": stack,
    }


def get_problem(report: dict) -> str:
    frames = [re.sub(r"\+?0x[0-9a-f]+", "", frame) if "SYNTRA" not in frame else frame for frame in report["stack"]]
    key = "\n".join([report["version"], report["reason"], *frames[:12]])
    return hashlib.sha256(key.encode()).hexdigest()[:16]


class Storage:
    def __init__(self, folder: Path):
        self.folder = folder
        self.lock = threading.Lock()
        folder.mkdir(parents=True, exist_ok=True)

    def store(self, report: dict) -> bool:
        problem = self.folder / f"{report['version']}-{get_problem(report)}"
        with self.lock:
            if not problem.exists() and sum(1 for _ in self.folder.iterdir()) >= MAX_PROBLEMS:
                return False
            problem.mkdir(exist_ok=True)
            target = problem / f"{report['id']}.json"
            if target.exists():
                return True
            if sum(1 for _ in problem.glob("*.json")) >= MAX_PER_PROBLEM:
                return True
            temporary = target.with_suffix(".tmp")
            temporary.write_text(json.dumps(report | {"received": int(time.time())}, indent=1), encoding="utf-8")
            os.replace(temporary, target)
        return True


class RateLimit:
    def __init__(self, limit: int = REPORTS_PER_HOUR, seconds: int = 3600):
        self.limit = limit
        self.seconds = seconds
        self.salt = os.urandom(16)
        self.lock = threading.Lock()
        self.visits: OrderedDict[bytes, list[float]] = OrderedDict()

    def allows(self, address: str) -> bool:
        now = time.monotonic()
        key = hashlib.sha256(self.salt + address.encode()).digest()
        with self.lock:
            recent = [visit for visit in self.visits.pop(key, []) if now - visit < self.seconds]
            allowed = len(recent) < self.limit
            self.visits[key] = [*recent, now] if allowed else recent
            while len(self.visits) > MAX_ADDRESSES:
                self.visits.popitem(last=False)
        return allowed


def create_server(address: tuple[str, int], folder: Path, behind_proxy: bool = False) -> ThreadingHTTPServer:
    storage = Storage(folder)
    limit = RateLimit()

    class Handler(BaseHTTPRequestHandler):
        timeout = TIMEOUT_SECONDS
        server_version = "SYNTRA"
        sys_version = ""

        def answer(self, status: int) -> None:
            self.send_response(status)
            self.send_header("Content-Length", "0")
            self.send_header("Connection", "close")
            self.end_headers()
            self.close_connection = True

        def get_address(self) -> str:
            forwarded = self.headers.get("X-Forwarded-For", "") if behind_proxy else ""
            return forwarded.split(",")[-1].strip() or self.client_address[0]

        def do_GET(self) -> None:
            self.answer(200 if self.path == "/health" else 404)

        def do_POST(self) -> None:
            if self.path != "/v1/crash":
                self.answer(404)
                return
            length = self.headers.get("Content-Length", "")
            if not re.fullmatch(r"\d{1,9}", length) or "Transfer-Encoding" in self.headers:
                self.answer(400)
                return
            if int(length) > MAX_BODY:
                self.answer(413)
                return
            if self.headers.get_content_type() != "application/json":
                self.answer(400)
                return
            if not limit.allows(self.get_address()):
                self.answer(429)
                return
            try:
                report = check_report(self.rfile.read(int(length)))
            except InvalidReport:
                self.answer(422)
                return
            self.answer(204 if storage.store(report) else 503)

        def log_message(self, text: str, *values: object) -> None:
            pass

    return ThreadingHTTPServer(address, Handler)


def print_summary(folder: Path) -> None:
    problems = []
    for problem in folder.iterdir():
        reports = [json.loads(file.read_text(encoding="utf-8")) for file in problem.glob("*.json")]
        if reports:
            problems.append((len(reports), problem.name, reports))
    for count, name, reports in sorted(problems, reverse=True, key=lambda entry: entry[:2]):
        newest = max(reports, key=lambda report: report["received"])
        systems = Counter(report["system"].split(",")[0] for report in reports)
        print(f"{count:4}x  {name}  {newest['reason']}  {newest['message']}")
        print("       " + ", ".join(f"{system} ({number})" for system, number in systems.most_common()))
        for frame in [frame for frame in newest["stack"] if "SYNTRA" in frame][:6]:
            print(f"       {frame}")


def main() -> None:
    parser = argparse.ArgumentParser(description="Receives crash reports of SYNTRA")
    parser.add_argument("--folder", type=Path, default=Path("reports"))
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8080)
    parser.add_argument("--behind-proxy", action="store_true", help="read the sender's address from X-Forwarded-For")
    parser.add_argument("--list", action="store_true", help="show the stored crashes and exit")
    options = parser.parse_args()
    if options.list:
        print_summary(options.folder)
        return

    server = create_server((options.host, options.port), options.folder, options.behind_proxy)
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(0))
    server.serve_forever()


if __name__ == "__main__":
    main()
