"""A real TUI and phone client sharing one isolated session. Loopback only."""
import http.client
import json
import os
import socket
import tempfile
import time
import threading
from pathlib import Path

from loopback import chat_server, terminal

HOST = "127.0.0.1"
PORT = 8081
HEADERS = {"Content-Type": "application/json", "X-KeebCode": "remote",
           "Origin": f"http://{HOST}:{PORT}"}


def setup(home, server):
    config = Path(home) / ".keebcode"
    (config / "skills").mkdir(parents=True)
    (config / "config").mkdir()
    (config / "skills/Review.md").write_text("Review skill\n")
    (config / "config" / "settings.toml").write_text(
        '[history]\nenabled = true\nflush_interval_ms = 25\n'
        '[tools]\nenabled = ["read","shell","edit"]\n'
        '[prompts]\ncompaction = "fixture summary"\n')
    (config / "config" / "models.toml").write_text(
        '[general]\nmodel = "test"\n'
        f'[test]\nendpoint = "http://127.0.0.1:{server.server_port}/v1/"\n'
        'model = "fixture"\nname = "Test model"\ncontext = 32768\nmax_tokens = 128\n'
        'thinking_levels = ["off", "low"]\nthinking_format = "chat_template_kwargs"\n')
    server.script = [
        ([("shell", {"command": "echo denied-output"}),
          ("shell", {"command": "echo model-output"})], 500, 10, 3, "stop"),
        ("Verified the result.", 600, 10, 3, "stop"),
    ]
    return config


def request(data=None, path="/remote", status=200, **headers):
    con = http.client.HTTPConnection(HOST, PORT, timeout=3)
    try:
        if data is None:
            con.request("GET", path, headers=headers)
        else:
            con.request("POST", path, json.dumps(data), {**HEADERS, **headers})
        res = con.getresponse()
        payload = res.read()
        assert res.status == status, (res.status, payload[:200])
        assert "no-store" in res.getheader("Cache-Control")
        return json.loads(payload) if status == 200 and data is not None else payload
    finally:
        con.close()


def disabled():
    try:
        socket.create_connection((HOST, PORT), timeout=1).close()
    except ConnectionRefusedError:
        return
    raise AssertionError("Unexpected listener")


def poll(**cursor):
    return request(dict(op="poll", **cursor))


def text(state):
    return "".join(item["text"] for item in state["changes"])


def act(op, **args):
    state = poll()
    result = request(dict(ticket=state["ticket"], op=op, **args))
    assert result.get("ok"), result
    return poll()


def idle():
    until = time.monotonic() + 3
    while time.monotonic() < until:
        state = poll()
        if not state["busy"]:
            return state
    raise AssertionError("TUI stayed busy")


def exercise(home, config, server):
    os.environ.pop("KEEBCODE_REMOTE", None)
    with terminal(home, 160) as (fd, _, wait, _):
        os.write(fd, b"/remote\r")
        wait(b"Remote unavailable")
        disabled()
    os.environ["KEEBCODE_REMOTE"] = "1"
    with terminal(home, 160) as (fd, _, wait, startup):
        assert b"REMOTE" in startup
        assert b"remote.js" in request()
        assert b"remote.js" in request(Host="localhost:8081")
        assert b"remote.js" in request(Host="192.0.2.10:8081")
        assert b"function poll" in request(path="/remote.js")
        request(path="/", status=403)
        request({"op":"poll"}, status=403, Origin="http://other.test")
        request({"op":"poll"}, status=403, Host="other.test")
        request({"op":"poll"}, status=403, **{"X-KeebCode": ""})
        first = poll()
        assert first["reset"] and "/remote" in first["commands"] and "/approve" in first["commands"]
        cursor = {k:first[k] for k in ("epoch", "row", "offset")}
        assert not poll(**cursor)["changes"]
        assert act("mode")["mode"] == "Plan"
        assert "error" in request(dict(op="mode", ticket=first["ticket"]))
        assert act("mode")["mode"] == "Execute"
        assert act("effort")["effort"] == "off"
        assert act("send", text="/models")["view"] == "picker"
        assert act("pick", index=0)["view"] == "chat"
        os.write(fd, b"!echo from-desktop\r")
        output = wait(b"from-desktop")
        if b"exit=0" not in output:
            wait(b"exit=0")
        delta = poll(**cursor)
        assert "from-desktop" in text(delta) and "Remote on" not in text(delta)
        act("send", text="!echo from-phone")
        output = wait(b"from-phone")
        if b"exit=0" not in output:
            wait(b"exit=0")
        assert "from-phone" in text(poll())
        assert act("send", text="/skill")["view"] == "picker"
        assert act("pick", index=0)["staged"] == ["Review"]
        server.hold_tool = True
        server.started = threading.Event()
        server.release = threading.Event()
        act("send", text="hello from phone")
        assert server.started.wait(timeout=2)
        state = poll()
        assert state["preview"][0]["text"].startswith('{"command"')
        more = poll(epoch=state["epoch"], row=state["row"], offset=state["offset"],
                    stream=state["stream"], positions=[state["preview"][0]["offset"]])
        assert not more["preview"][0]["text"]
        server.hold_tool = False
        server.release.set()
        wait(b"Y approve")
        pending = poll()
        assert pending["view"] == "approval"
        assert pending["changes"][pending["approvalRow"]]["text"] == "TOOL  shell  echo denied-output"
        assert "error" in request(dict(op="approve", ticket=state["ticket"]))
        assert "error" in request(dict(op="send", ticket=pending["ticket"], text="/approve off"))
        state = act("deny", reason="use the other command")
        assert state["changes"][state["approvalRow"]]["text"] == "TOOL  shell  echo model-output"
        assert "error" in request(dict(op="approve", ticket=pending["ticket"]))
        assert len(server.requests) == 1
        act("approve")
        wait(b"Verified the result.")
        state = idle()
        assert server.requests[-1]["messages"][-2:] == [
            {"role":"tool","tool_call_id":"call_0","content":"ERROR Shell command denied by user.\nReason: use the other command"},
            {"role":"tool","tool_call_id":"call_1","content":"OK shell exit=0\nmodel-output\n"}]
        assert not state["busy"] and "model-output" in text(state)
        assert any(c["kind"] == "Thinking" and c["text"] == "checking" for c in state["changes"])
        assert server.requests[0]["messages"] == [
            {"role":"system", "content":"Review skill\n"}, {"role":"user", "content":"hello from phone"}]
        assert json.loads(text(act("inspect"))) == server.requests[-1]
        act("back")
        server.script = [("candidate", 550, 10, 3, "stop"), ("accepted", 580, 10, 3, "stop")]
        act("send", text="/compact")
        state = idle()
        wait(b"A accept")
        assert state["view"] == "compact" and state["canAccept"] and "candidate" in text(state)
        act("retry", text="Keep the build command")
        assert "accepted" in text(idle())
        wait(b"A accept")
        assert server.requests[-1]["messages"][-1]["content"] == "fixture summary\n\nKeep the build command"
        assert act("accept")["view"] == "chat"
        wait(b"Compaction applied")
        state = act("send", text="/new")
        assert not text(state) and poll(**cursor)["reset"]
        assert act("send", text="/history")["items"]
        assert act("open", index=0)["view"] == "session"
        state = act("resume")
        assert "Verified the result." in text(state) and "from-phone" not in text(state)
        wait(b"Session resumed")
        assert json.loads(text(act("inspect"))) == server.requests[-1]
        act("back")
        act("send", text="continue")
        idle()
        wait(b"  OK")
        assert server.requests[-1]["messages"] == server.requests[0]["messages"] + [
            {"role":"assistant","content":"accepted"}, {"role":"user","content":"continue"}]
        logs = list((config / "history").rglob("*.jsonl"))
        assert len(logs) == 1 and b"from-desktop" not in logs[0].read_bytes()
        act("send", text="!sleep 10")
        wait(b"sleep 10")
        act("cancel")
        wait(b"Cancelled")
        # Bounded deltas must reconstruct multibyte characters across page breaks.
        note = "x" * 131071 + "\u2603" + "end"
        act("send", text="/new")
        first = act("send", text="/mark " + note)
        assert first["more"]
        page = poll(epoch=first["epoch"], row=first["row"], offset=first["offset"])
        assert page["changes"][0]["append"] and text(first) + text(page) == note
        # A phone opening midway through a long session must receive the
        # entire command before showing the buttons. No separate payload copy.
        act("send", text="/new")
        act("send", text="/mark " + "x" * 131000)
        command = "echo start #" + "x" * 1024 + "\necho end"
        server.script = [([("shell", {"command": command})], 500, 10, 3, "tool_calls")]
        act("send", text="long review")
        wait(b"Y approve")
        first = poll()
        assert first["view"] == "approval" and first["more"] and "approvalRow" not in first
        page = poll(epoch=first["epoch"], row=first["row"], offset=first["offset"])
        assert not page["more"] and page["approvalRow"] == first["row"]
        assert first["changes"][-1]["text"] + text(page) == "TOOL  shell  " + command
        os.write(fd, b"\033[27u")
        wait(b"Context retained")
        assert "error" in request(dict(op="approve", ticket=page["ticket"]))
        os.write(fd, b"/remote\r")
        wait(b"Remote off")
        disabled()
        os.write(fd, b"/remote\r")
        wait(b"REMOTE")
        assert "error" in request(dict(op="mode", ticket=state["ticket"]))
        assert request(dict(op="off", ticket=poll()["ticket"]))["off"]
        wait(b"Remote off")
        disabled()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as home, chat_server() as server:
        exercise(home, setup(home, server), server)
