"""Per-call shell decisions through the real terminal and loopback provider."""
import json
import os
from pathlib import Path
import shutil
import termios
import threading
import time


def exercise_approvals(server, home, terminal):
    root = Path(home) / "approvals"
    work = root / "work"
    config = root / ".keebcode" / "config"
    config.mkdir(parents=True)
    shutil.copyfile(Path(home) / ".keebcode/config/models.toml", config / "models.toml")
    (config / "settings.toml").write_text(
        '[tools]\nenabled = ["shell","read"]\nmax_result_bytes = 512\n'
        '[history]\nenabled = true\nflush_interval_ms = 1\n')
    server.requests.clear()
    server.wire.clear()
    long_command = "touch denied\n#" + "x" * 600 + "\n#\033[2J\u202e\n# END-OF-COMMAND"
    batch = [
        ("shell", {"command": long_command}),
        ("shell", {"command": "touch also-denied"}),
        ("shell", {"command": "echo once >> count\ncat count", "timeout_seconds": 1}),
        ("read", {"path": "count"}),
    ]
    server.script = [
        (batch, 300, 20, 3, "tool_calls"),
        ("Batch finished", 850, 10, 3, "stop"),
        ([("shell", {"command": "touch auto; while [ ! -e release ]; do sleep 0.02; done"}),
          ("shell", {"command": "touch denied"})], 950, 10, 3, "tool_calls"),
        ("Automatic run finished", 1100, 10, 3, "stop"),
        ([("shell", {"command": "touch cancelled"}),
          ("shell", {"command": "touch skipped"})], 1200, 10, 3, "tool_calls"),
    ]

    def keys(data):
        os.write(master, data)

    def absent():
        for name in ("denied", "also-denied", "cancelled", "skipped"):
            assert not (work / name).exists(), name

    with terminal(str(root), 64, rows=15) as (master, child, wait, _):
        keys(b"!echo private\r")
        wait(b"OK shell exit=0")
        keys(b"review commands\rmy draft")
        shown = wait(b"Y approve")
        assert b"TOOL  shell  touch denied" in shown and b"lines below" in shown
        assert b"Shell  0:" not in shown
        # Enter alone, a bracketed paste and a cancelled choice cannot execute.
        keys(b"\r\033[200~y\r\033[201~\033[F")
        tail = wait(b"END-OF-COMMAND")
        assert b"\\u001b[2J\\u202e" in tail
        keys(b"\033[H")
        wait(b"touch denied")
        termios.tcsetwinsize(master, (16, 54))
        wait(b"Y approve")
        keys(b"\033[6~\033[6~")
        wait(b"END-OF-COMMAND")
        keys(b"y")
        wait(b"Enter approve")
        keys(b"\033[27u")
        wait(b"Y approve")
        assert len(server.requests) == 1 and not (work / "count").exists()
        absent()
        keys(b"n")
        wait(b"Optional reason")
        keys(b"\033[200~" + b"x" * 512 + b"\033[201~\r")
        wait(b"Denial reason exceeds tool space")
        reason = "/approve off\n  leave this file alone \u2603  "
        # A second decision from the same input buffer must never carry over.
        keys(b"\001\033[200~" + reason.encode() + b"\033[201~\ry\r")
        wait(b"touch also-denied")
        assert len(server.requests) == 1
        absent()
        keys(b"n\r")
        wait(b"[timeout 1s]")
        # Review time must not count towards the requested one-second timeout.
        time.sleep(1.1)
        assert not (work / "count").exists()
        keys(b"y\r")
        done = wait(b"Batch finished")
        if b"my draft" not in done:
            wait(b"my draft")
        assert (work / "count").read_text() == "once\n"
        absent()

        denied = "ERROR Shell command denied by user."
        first, continuation = server.requests
        assert first["messages"] == [{"role": "user", "content": "review commands"}]
        messages = first["messages"] + [
            {"role": "assistant", "content": "", "reasoning_content": "checking", "tool_calls": [
                {"id": f"call_{i}", "type": "function",
                 "function": {"name": name, "arguments": json.dumps(args)}}
                for i, (name, args) in enumerate(batch)]},
            {"role": "tool", "tool_call_id": "call_0", "content": denied + "\nReason: " + reason},
            {"role": "tool", "tool_call_id": "call_1", "content": denied},
            {"role": "tool", "tool_call_id": "call_2", "content": "OK shell exit=0\nonce\n"},
        ]
        read = continuation["messages"][-1]
        assert read["tool_call_id"] == "call_3" and "once" in read["content"]
        assert continuation == {**first, "messages": messages + [read]}
        termios.tcsetwinsize(master, (32, 130))
        server.started = threading.Event()
        server.release = threading.Event()
        server.hold_tool = True
        keys(b"\001run automatically\r")
        assert server.started.wait(3)
        keys(b"/approve\r")
        wait(b"Shell auto")
        assert len(server.requests) == 3
        server.hold_tool = False
        server.release.set()
        assert b"Y approve" not in wait(b"TOOL  shell  touch auto")
        keys(b"/approve on\r")
        wait(b"Shell approval on")
        (work / "release").touch()
        wait(b"Y approve")
        keys(b"n\r")
        wait(b"Automatic run finished")
        assert (work / "auto").exists()
        absent()
        assert first["tools"] == server.requests[-1]["tools"]
        assert server.requests[-1]["messages"][-4] == {"role": "user", "content": "run automatically"}
        assert server.requests[-1]["messages"][-1]["content"] == denied
        keys(b"cancel review\r")
        wait(b"Y approve")
        keys(b"/approve off\r")
        wait(b"Shell auto")
        absent()
        keys(b"\033[27u")
        wait(b"Context retained")
        absent()
        keys(b"/quit\r")
        assert child.wait(timeout=3) == 0

    log, = (root / ".keebcode/history").glob("*.jsonl")
    events = [json.loads(line) for line in log.read_bytes().splitlines()]
    results = [event for event in events if event["type"] == "tool_result"]
    assert not any(event["type"] == "queued" for event in events)
    assert not results[0]["cancelled"] and not results[0]["success"] and results[0]["duration_ms"] == 0
    assert results[0]["text"] == messages[2]["content"] and results[-1]["cancelled"]
    assert len(server.requests) == 5
    server.script = [
        ([("shell", {"command": "touch skipped"})], 1500, 10, 3, "tool_calls"),
        ([("shell", {"command": "touch cancelled"})], 100, 10, 3, "tool_calls"),
        ([("shell", {"command": " "}), ("shell", {"command": "touch denied", "timeout_seconds": 0})],
         200, 10, 3, "tool_calls"),
        ("Invalid calls rejected", 300, 10, 3, "stop"),
        ([("shell", {"command": "touch skipped"})], 400, 10, 3, "tool_calls"),
    ]
    with terminal(str(root), 120) as (master, child, wait, _):
        keys(b"/approve off\r/history\r")
        wait(b"Project history")
        keys(b"r")
        wait(b"Session resumed")
        assert len(server.requests) == 5 and (work / "count").read_text() == "once\n"
        keys(b"after resume\r")
        wait(b"Y approve")
        assert server.requests[-1]["messages"][:len(messages)] == messages
        keys(b"\033[27u")
        wait(b"Context retained")
        keys(b"/approve off\r/new\rnew task\r")
        wait(b"Y approve")
        assert server.requests[-1]["messages"] == [{"role": "user", "content": "new task"}]
        keys(b"\033[27u")
        wait(b"Context retained")
        keys(b"/approve on\rcheck arguments\r")
        assert b"Y approve" not in wait(b"Invalid calls rejected")
        assert [m["content"] for m in server.requests[-1]["messages"][-2:]] == [
            "ERROR supply a nonempty shell command",
            "ERROR shell timeout_seconds must be a positive integer."]
        keys(b"exit during review\r")
        wait(b"Y approve")
        keys(b"\004")
        assert child.wait(timeout=3) == 0
        absent()
