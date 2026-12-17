#!/usr/bin/env python3
"""End-to-end MCP test: starts `syntra-cli serve-mcp`, talks to it over HTTP (legacy and 2026-07-28
protocol) and through the `syntra-mcp` stdio bridge. Usage: test_mcp.py --cli <syntra-cli> --bridge <syntra-mcp>"""

import argparse
import json
import os
import socket
import subprocess
import sys
import tempfile
import queue
import threading
import time
import urllib.error
import urllib.request

MODERN = "2026-07-28"
META = {"io.modelcontextprotocol/protocolVersion": MODERN, "io.modelcontextprotocol/clientCapabilities": {}}
failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def post(port, token, body, headers=None):
    data = json.dumps(body).encode()
    req = urllib.request.Request(f"http://127.0.0.1:{port}/mcp", data=data, method="POST")
    req.add_header("Content-Type", "application/json")
    req.add_header("Accept", "application/json, text/event-stream")
    if token is not None:
        req.add_header("Authorization", f"Bearer {token}")
    for k, v in (headers or {}).items():
        req.add_header(k, v)
    try:
        with urllib.request.urlopen(req, timeout=60) as r:
            text = r.read().decode()
            return r.status, (json.loads(text) if text else None), r.headers
    except urllib.error.HTTPError as e:
        text = e.read().decode()
        return e.code, (json.loads(text) if text else None), e.headers


def modern(port, token, method, params=None, id_=1, name=None):
    p = dict(params or {})
    p["_meta"] = META
    headers = {"MCP-Protocol-Version": MODERN, "Mcp-Method": method}
    if name is not None:
        headers["Mcp-Name"] = name
    return post(port, token, {"jsonrpc": "2.0", "id": id_, "method": method, "params": p}, headers)


def tool(port, token, name, args):
    status, body, _ = modern(port, token, "tools/call", {"name": name, "arguments": args}, name=name)
    assert status == 200, (status, body)
    return body["result"]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cli", required=True)
    ap.add_argument("--bridge", required=True)
    a = ap.parse_args()

    tmp = tempfile.mkdtemp(prefix="syntra-mcp-test-")
    port, token = free_port(), "t0k3n-for-tests"
    server = subprocess.Popen([a.cli, "serve-mcp", "--port", str(port), "--token", token, "--settings", os.path.join(tmp, "s.settings"),
                               "--export-dir", os.path.join(tmp, "exports"), "--allow", tmp],
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    try:
        deadline = time.time() + 30
        while time.time() < deadline:
            line = server.stdout.readline()
            if "listening" in line:
                break
            if server.poll() is not None:
                print("server exited early"); return 1
        else:
            print("server did not start"); return 1

        # --- auth and transport rules
        check(post(port, None, {"jsonrpc": "2.0", "id": 1, "method": "ping"})[0] == 401, "no token -> 401")
        check(post(port, "wrong", {"jsonrpc": "2.0", "id": 1, "method": "ping"})[0] == 401, "wrong token -> 401")
        check(post(port, token, {"jsonrpc": "2.0", "id": 1, "method": "ping"}, {"Origin": "https://evil.example"})[0] == 403, "foreign Origin -> 403")
        def get_status(headers):
            req = urllib.request.Request(f"http://127.0.0.1:{port}/mcp", method="GET", headers=headers)
            try:
                urllib.request.urlopen(req, timeout=5)
                return 200
            except urllib.error.HTTPError as e:
                return e.code
        check(get_status({}) == 401, "GET without token -> 401")
        check(get_status({"Authorization": f"Bearer {token}"}) == 405, "GET without session -> 405 (no event stream)")
        check(get_status({"Authorization": f"Bearer {token}", "Mcp-Session-Id": "nope"}) == 404, "GET with unknown session -> 404")

        # --- legacy handshake
        status, body, headers = post(port, token, {"jsonrpc": "2.0", "id": 1, "method": "initialize",
                                                   "params": {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "t", "version": "1"}}})
        session = headers.get("Mcp-Session-Id")
        check(status == 200 and session, "legacy initialize returns a session")
        check(body["result"]["protocolVersion"] == "2025-06-18", "legacy version negotiated")
        status, _, _ = post(port, token, {"jsonrpc": "2.0", "method": "notifications/initialized"}, {"Mcp-Session-Id": session})
        check(status == 202, "notification -> 202")
        status, body, _ = post(port, token, {"jsonrpc": "2.0", "id": 2, "method": "tools/list"},
                               {"Mcp-Session-Id": session, "MCP-Protocol-Version": "2025-06-18"})
        names = [t["name"] for t in body["result"]["tools"]]
        check(status == 200 and "set_steps" in names and "render" in names, f"legacy tools/list ({len(names)} tools)")

        # --- legacy: subscribe to the project and get notifications on the event stream (GET /mcp)
        check(body is not None, "legacy session ready")
        status, body, _ = post(port, token, {"jsonrpc": "2.0", "id": 4, "method": "resources/subscribe", "params": {"uri": "syntra://project"}},
                               {"Mcp-Session-Id": session, "MCP-Protocol-Version": "2025-06-18"})
        check(status == 200 and "result" in body, "resources/subscribe")
        events = queue.Queue()

        def read_stream():
            req = urllib.request.Request(f"http://127.0.0.1:{port}/mcp", headers={
                "Authorization": f"Bearer {token}", "Accept": "text/event-stream", "Mcp-Session-Id": session})
            try:
                with urllib.request.urlopen(req, timeout=20) as r:
                    for raw in r:
                        line = raw.decode().strip()
                        if line.startswith("data:"):
                            events.put(json.loads(line[5:]))
            except Exception as e:  # closed at the end of the test
                events.put({"error": str(e)})

        threading.Thread(target=read_stream, daemon=True).start()
        time.sleep(0.3)
        post(port, token, {"jsonrpc": "2.0", "id": 5, "method": "tools/call", "params": {"name": "set_tempo", "arguments": {"bpm": 133}}},
             {"Mcp-Session-Id": session, "MCP-Protocol-Version": "2025-06-18"})
        try:
            note = events.get(timeout=5)
        except queue.Empty:
            note = {}
        check(note.get("method") == "notifications/resources/updated" and note.get("params", {}).get("uri") == "syntra://project",
              f"project change is notified on the event stream ({note})")

        # --- modern protocol
        status, body, _ = modern(port, token, "server/discover")
        check(status == 200 and body["result"]["supportedVersions"] == [MODERN], "server/discover")
        status, body, _ = post(port, token, {"jsonrpc": "2.0", "id": 3, "method": "tools/list", "params": {"_meta": META}},
                               {"MCP-Protocol-Version": MODERN})
        check(status == 400 and body["error"]["code"] == -32020, "missing Mcp-Method -> 400/-32020")

        # --- make a beat and listen to it
        r = tool(port, token, "add_channel", {"name": "Kick", "processorType": "builtin:testtone"})
        check(not r["isError"], "add_channel")
        pat = tool(port, token, "get_pattern", {})
        check(not pat["isError"] and "Kick" in json.dumps(pat.get("structuredContent", {})), "add_channel puts the channel into the current pattern")
        r = tool(port, token, "set_steps", {"channel": "Kick", "steps": "x---x---x---x---", "key": "A3"})
        check(not r["isError"] and r["structuredContent"]["hits"] == 4, "set_steps")
        r = tool(port, token, "render", {"mode": "pattern", "tailSeconds": 0.5, "fileName": "e2e"})
        stats = r.get("structuredContent", {})
        check(not r["isError"] and not stats.get("silent", True) and os.path.exists(stats.get("file", "")), f"render -> {stats.get('lufs')} LUFS")
        r = tool(port, token, "export_musicxml", {"fileName": "e2e"})
        xml_file = r.get("structuredContent", {}).get("file", "")
        check(not r["isError"] and xml_file.endswith(".musicxml") and os.path.exists(xml_file), "export_musicxml")
        r = tool(port, token, "map_controller", {"cc": 74, "target": "master/volume", "min": 0.2, "max": 0.9})
        check(not r["isError"], "map_controller")
        r = tool(port, token, "list_controller_mappings", {})
        maps = r["structuredContent"]["mappings"]
        check(len(maps) == 1 and maps[0]["cc"] == 74 and maps[0]["max"] == 0.9, "list_controller_mappings")
        r = tool(port, token, "map_controller", {"cc": 7, "target": "channel:nope/volume"})
        check(r["isError"], "map_controller rejects unknown targets")
        r = tool(port, token, "remove_controller_mapping", {"id": maps[0]["id"]})
        check(not r["isError"] and not tool(port, token, "list_controller_mappings", {})["structuredContent"]["mappings"],
              "remove_controller_mapping")
        r = tool(port, token, "undo", {})
        check(len(tool(port, token, "list_controller_mappings", {})["structuredContent"]["mappings"]) == 1, "undo restores the mapping")
        r = tool(port, token, "midi_learn", {"target": "master/volume"})
        check(not r["isError"], "midi_learn")
        tool(port, token, "midi_learn", {"target": ""})
        r = tool(port, token, "undo", {})
        r = tool(port, token, "arm_insert", {"insert": 1, "armed": True, "input": "3"})
        check(not r["isError"] and r["structuredContent"]["armed"] and r["structuredContent"]["input"] == "3", "arm_insert")
        r = tool(port, token, "arm_insert", {"insert": 0, "armed": True})
        check(r["isError"], "arm_insert refuses the master")
        tool(port, token, "undo", {})
        r = tool(port, token, "render", {"mode": "pattern", "tailSeconds": 0.2, "fileName": "e2e", "format": "flac", "stems": True})
        stats = r.get("structuredContent", {})
        check(not r["isError"] and stats.get("file", "").endswith(".flac") and os.path.exists(stats["file"]), "render flac stems")
        r = tool(port, token, "set_time_signature", {"bar": 3, "numerator": 3, "denominator": 4})
        sigs = r.get("structuredContent", {}).get("timeSignatures", [])
        check(not r["isError"] and len(sigs) == 2 and sigs[1]["bar"] == 3 and sigs[1]["startBeat"] == 8, "set_time_signature from bar 3")
        tool(port, token, "undo", {})
        r = tool(port, token, "undo", {})
        check("set_steps" in r["content"][0]["text"], "undo reverts the AI's last change")
        save_path = os.path.join(tmp, "beat.snt")
        r = tool(port, token, "save_project", {"path": save_path})
        r2 = tool(port, token, "save_project", {"path": os.path.join(tmp, "collected.snt"), "collectSamples": True})
        check(not r2["isError"] and r2["structuredContent"]["collectedSamples"] == 0, "save_project with collectSamples")
        check(not r["isError"] and os.path.exists(save_path), "save_project inside an allowed folder")
        r = tool(port, token, "save_project", {"path": "/tmp/../etc/hack.snt"})
        check(r["isError"], "save_project outside allowed folders is refused")

        # --- stdio bridge
        lines = [
            {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"protocolVersion": "2025-11-25", "capabilities": {}, "clientInfo": {"name": "b", "version": "1"}}},
            {"jsonrpc": "2.0", "method": "notifications/initialized"},
            {"jsonrpc": "2.0", "id": 2, "method": "tools/call", "params": {"name": "list_channels", "arguments": {}}},
            {"jsonrpc": "2.0", "id": 3, "method": "tools/call", "params": {"name": "get_transport_state", "arguments": {}, "_meta": META}},
        ]
        proc = subprocess.run([a.bridge, "--port", str(port), "--token", token], input="\n".join(json.dumps(l) for l in lines) + "\n",
                              capture_output=True, text=True, timeout=60)
        replies = [json.loads(l) for l in proc.stdout.splitlines() if l.strip()]
        check(len(replies) == 3, f"bridge: one reply per request ({len(replies)})")
        check(all("result" in r for r in replies), "bridge: all replies are results")
        if len(replies) == 3:
            check("Kick" in replies[1]["result"]["content"][0]["text"], "bridge: legacy tool call works")
            check(replies[2]["result"].get("resultType") == "complete", "bridge: modern tool call works")

        # bridge passes notifications on to stdout
        bridge = subprocess.Popen([a.bridge, "--port", str(port), "--token", token], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        out = queue.Queue()
        threading.Thread(target=lambda: [out.put(l) for l in bridge.stdout], daemon=True).start()
        for l in [{"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "b", "version": "1"}}},
                  {"jsonrpc": "2.0", "method": "notifications/initialized"},
                  {"jsonrpc": "2.0", "id": 2, "method": "resources/subscribe", "params": {"uri": "syntra://project"}}]:
            bridge.stdin.write(json.dumps(l) + "\n")
            bridge.stdin.flush()
        time.sleep(1.0)
        tool(port, token, "set_tempo", {"bpm": 120})
        got = False
        deadline = time.time() + 6
        while time.time() < deadline and not got:
            try:
                got = "notifications/resources/updated" in out.get(timeout=0.5)
            except queue.Empty:
                pass
        check(got, "bridge: project change notification arrives on stdout")
        bridge.stdin.close()
        try:
            bridge.wait(timeout=10)
            check(True, "bridge exits when stdin closes")
        except subprocess.TimeoutExpired:
            bridge.kill()
            check(False, "bridge exits when stdin closes")

        proc = subprocess.run([a.bridge, "--port", str(free_port()), "--token", token],
                              input=json.dumps({"jsonrpc": "2.0", "id": 9, "method": "ping"}) + "\n", capture_output=True, text=True, timeout=30)
        reply = json.loads(proc.stdout.strip() or "{}")
        check("not running" in reply.get("error", {}).get("message", ""), "bridge: clear error when SYNTRA is not running")
    finally:
        server.terminate()
        try:
            server.wait(timeout=10)
        except subprocess.TimeoutExpired:
            server.kill()

    print(f"\n{len(failures)} failure(s)")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
