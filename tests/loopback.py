"""Exercise the actual binary against a disposable loopback server inside the build."""
import json
import os
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path
import re
import select
import subprocess
import sys
import tempfile
import termios
import threading
import time
from contextlib import contextmanager
from tool_flow import exercise_tools
from history_flow import exercise_history
from selection_flow import exercise_selection
from scroll_flow import exercise_scrolling
from queue_flow import exercise_queue
from loop_flow import exercise_loops
from snapshot_flow import exercise_snapshots
from question_flow import exercise_questions
from approval_flow import exercise_approvals
from skill_flow import exercise_skills


class Chat(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path != "/v1/models":
            self.send_error(404)
            return
        self.send_response(200)
        body = b'{"data":[{"id":"fixture"}]}'
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_POST(self):
        if self.path != "/v1/chat/completions":
            self.send_error(404)
            return
        raw = self.rfile.read(int(self.headers["Content-Length"]))
        self.server.wire.append(raw)
        request = json.loads(raw)
        self.server.requests.append(request)
        if self.server.pause:
            self.server.started.set()
            self.server.release.wait(timeout=4)
            return
        if self.server.failure:
            self.send_error(400, "unsupported parameter")
            return
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.send_header("Transfer-Encoding", "chunked")
        self.end_headers()
        item = self.server.script.pop(0) if self.server.script else (
            self.server.reply, 70, 4, 3, self.server.reason)
        reply, prompt, completion, reasoning, reason = item[:5]
        thinking_parts = item[5] if len(item) > 5 else ["checking"]
        events = [{"choices": [{"delta": {"reasoning_content": part}}]}
                  for part in thinking_parts]
        if isinstance(reply, list):
            for index, (name, inputs) in enumerate(reply):
                encoded = json.dumps(inputs)
                cut = max(1, len(encoded) - 3)
                first = {"index": index, "id": f"call_{index}", "type": "function",
                         "function": {"name": name, "arguments": encoded[:cut]}}
                last = {"index": index, "function": {"arguments": encoded[cut:]}}
                for fragment in (first, last):
                    events.append({"choices": [{"delta": {"tool_calls": [fragment]}}]})
            reply, reason = "", "tool_calls"
        for event in events + [
            {"choices": [{"delta": {"content": reply}, "finish_reason": reason}]},
            {"choices": [], "usage": {"prompt_tokens": prompt, "completion_tokens": completion,
                                       "completion_tokens_details": {"reasoning_tokens": reasoning}}},
        ]:
            data = f"data: {json.dumps(event)}\r\n\r\n".encode()
            for piece in (data[:2], data[2:]):
                self.wfile.write(f"{len(piece):x}\r\n".encode() + piece + b"\r\n")
            if (self.server.interrupt_on and event["choices"] and
                    self.server.interrupt_on in event["choices"][0].get("delta", {})):
                self.server.interrupt_on = None
                # Refuse to finish this stream. Only a client interrupt can unblock it.
                if select.select([self.connection], [], [], 3)[0] and not self.connection.recv(1):
                    self.server.interrupts += 1
                return
            if self.server.hold_thinking or (self.server.hold_tool and
                    event["choices"] and "tool_calls" in event["choices"][0].get("delta", {})):
                self.server.started.set()
                self.server.release.wait(timeout=4)
                if getattr(self.server, "disconnected", False):
                    self.server.disconnected = False
                    return
        self.wfile.write(b"e\r\ndata: [DONE]\n\n\r\n0\r\n\r\n")


@contextmanager
def terminal(home, columns, work=None, windows=False, rows=24):
    work = work or Path(home) / "work"
    work.mkdir(exist_ok=True)
    master, slave = os.openpty()
    termios.tcsetwinsize(slave, (rows, columns))
    env = {**os.environ, "HOME": home}
    if windows:
        env["KEEBCODE_WIN32_INPUT"] = "1"
    child = subprocess.Popen([sys.argv[1]], stdin=slave, stdout=slave, stderr=slave, cwd=work, env=env)

    def wait_for(marker, timeout=3):
        output = bytearray()
        deadline = time.monotonic() + timeout
        context = re.search(rb"Context (\d+)/", marker)
        pattern = (re.compile(re.escape(marker).replace(re.escape(context.group()),
                              rb"Context\ (\d+)/")) if context else None)
        def found():
            if not pattern:
                return marker in output
            expected = int(context.group(1))
            return any(expected <= int(m.group(1)) <= expected + 100
                       for m in pattern.finditer(output))
        while not found():
            remaining = deadline - time.monotonic()
            if remaining <= 0 or not select.select([master], [], [], remaining)[0]:
                raise AssertionError((marker, output[-1000:]))
            output.extend(os.read(master, 8192))
        return output

    try:
        startup = wait_for(b"Thinking ")
        yield master, child, wait_for, startup
    finally:
        if child.poll() is None:
            child.kill()
            child.wait()
        os.close(master)
        os.close(slave)


def exercise_terminal(server, home, columns, quit_command):
    with terminal(home, columns) as (master, child, wait_for, startup):
        assert b"\033[?1006h" in startup
        plain = re.sub(rb"\033\[[0-9;?<>]*[a-zA-Z]", b"", startup)
        assert b"  KeebCode" + b" " * (columns - 12 - len(b"Test model")) + b"Test model" in plain
        footer = plain[plain.rindex(b"  Execute"):]
        assert b"+ Web" not in footer
        assert len(footer) == columns - 2 and footer.endswith(b"Thinking auto"), footer
        usage = b"Sent 0   Received 0   Context 0/32768 (0.0%)"
        if columns >= 80:
            assert footer.index(usage) == (columns - len(usage)) // 2, footer
        else:
            assert usage in plain and usage not in footer
            os.write(master, b"/q\r")
            wait_for(b"> /quit")
            os.write(master, b"\r")
            assert child.wait(timeout=3) == 0
            return
        os.write(master, b"/")
        menu = wait_for(b"Esc dismiss")
        for name in (b"help", b"context", b"compact", b"models", b"skill", b"inspect", b"reload", b"new", b"history", b"mark", b"remote", b"approve", b"web"):
            assert b"/" + name in menu, menu
        os.write(master, b"\033[A")
        # A 24-row terminal scrolls the last commands into view on wrap.
        menu += wait_for(b"> /quit")
        assert b"/exit" in menu and b"/compact run" not in menu and b"/accept" not in menu
        os.write(master, b"co")
        matches = wait_for(b"> /context")
        assert b"/exit" not in matches
        os.write(master, b"\033[B")
        wait_for(b"> /compact")
        os.write(master, b"\033[A\r")
        wait_for(b"0 complete turns")
        os.write(master, b"/models\r")
        assert b"> test" in wait_for(b"Enter switch")
        os.write(master, b"\033[27u")
        os.write(master, b"\t")
        assert b"Thinking level changed to off" in wait_for(b"Thinking off")
        os.write(master, b"\033[200~first\nsecond\033[201~\033[13;2uthird")
        wait_for(b"third")
        assert not server.requests, "Paste or Shift+Enter submitted prematurely"
        os.write(master, b"\r")
        output = wait_for(b"Sent 70   Received 4   Context 71/32768 (0.2%)")
        assert b"checking" in output and b"OK" in output
        assert "tools" not in server.requests[0]
        assert server.requests[0]["chat_template_kwargs"] == {"reasoning_effort": "off"}
        assert server.requests[0]["messages"] == [{"role": "user", "content": "first\nsecond\nthird"}]
        os.write(master, b"\033OQ")
        wait_for(b"Latest request")
        os.write(master, b"\033[27usecond turn\r")
        wait_for(b"Sent 140   Received 8   Context 71/32768 (0.2%)")
        assert server.requests[1]["messages"][1] == {"role": "assistant", "content": "OK",
                                                   "reasoning_content": "checking"}
        os.write(master, b"/help\r/help\r")
        wait_for(b"End follows")
        os.write(master, b"\033[<64;10;4M")
        wait_for(b"3 lines below")
        # Editing the draft must not move a scrolled transcript.
        os.write(master, b"\033[200~abcdef\nx\n\n12345\033[201~")
        wait_for(b"12345")
        os.write(master, b"\033[A")
        moved = wait_for(b"\033[21;5H")
        assert b"4 lines below" not in moved
        os.write(master, b"\033OA\033[A\033[A!")
        wait_for(b"abcde!f")
        os.write(master, b"\033OB\033[B\033[B\033[B?")
        wait_for(b"12345?")
        os.write(master, b"\033[<65;10;4M")
        wait_for(b"End follows")
        os.write(master, b"\r")
        wait_for(b"Sent 210   Received 12")
        assert server.requests[-1]["messages"][-1]["content"] == "abcde!f\nx\n\n12345?"
        os.write(master, b"/new\r")
        wait_for(b"Sent 0   Received 0   Context 0/32768")
        os.write(master, quit_command + b"\r")
        assert child.wait(timeout=3) == 0
        assert len(server.requests) == 3


def exercise_windows(server, home):
    with terminal(home, 120, windows=True) as (master, child, wait_for, startup):
        assert b"\033[?9001h" in startup and b"\033[>1u" not in startup
        os.write(master, b"old draft\033[65;30;1;1;8;1_\033[8;14;8;1;0;1_")
        wait_for(b"\033[20;5H")
        os.write(master, b"\033[9;15;9;1;48;1_")
        wait_for(b"Plan mode")
        os.write(master, b"\033[9;15;9;1;16;1_")
        wait_for(b"Execute mode")
        os.write(master, b"\033[200~firstsecond\033[201~")
        wait_for(b"firstsecond")
        # Move left six cells and split the existing line between the words.
        os.write(master, b"\033[37;75;0;1;256;6_\033[13;28;13;1;48;1_\033[13;28;13;0;48;1_")
        split = wait_for(b"\033[21;5H")
        assert b"first" in split and b"second" in split
        assert not server.requests
        os.write(master, b"\033[13;28;13;1;32;1_")
        wait_for(b"Context 71/32768")
        assert server.requests[0]["messages"] == [{"role": "user", "content": "first\nsecond"}]
        os.write(master, b"/quit\r")
        wait_for(b"\033[?9001l")
        assert child.wait(timeout=3) == 0
        server.requests.clear()


def exercise_compaction(server, config):
    (config / "config" / "settings.toml").write_text(
        '[prompts]\ncompaction = "fixture summary"\n')
    server.started = threading.Event()
    server.release = threading.Event()
    with terminal(str(config.parent), 120) as (master, child, wait_for, _):
        def send(line, marker):
            os.write(master, line.encode() + b"\r")
            return wait_for(marker)

        def msg(role, content, thought=False):
            return {"role": role, "content": content, **({"reasoning_content": "checking"} if thought else {})}

        send("!pwd", b"OK shell exit=0")
        os.write(master, b"task\033[200~" + b"a" * (1024 * 1024 - 4) + b"\n\033[201~")
        wait_for(b"Draft unchanged")
        assert not server.requests
        server.reply = "older answer " * 60
        send("", b"Sent 70   Received 4")
        assert server.requests[0]["messages"] == [msg("user", "task")]
        send("/pin correction", b"Pinned after")
        assert len(server.requests) == 1
        initial = [msg("user", "task"), msg("user", "correction")]
        old = initial + [msg("assistant", server.reply, True)]
        expected = old + [msg("user", "fixture summary")]
        # A single short turn is eligible and starts a request immediately.
        server.reply = summary = "Progress: checked summary; next."
        output = send("/compact", b"A accept")
        assert b"Review summary" in output and b"checked summary" in output
        assert server.requests[-1]["messages"] == expected
        os.write(master, b"\033[27u")
        wait_for(b"Discarded.")
        assert len(server.requests) == 2
        server.reply = "recent answer"
        send("recent", b"Context 71/32768")
        assert server.requests[-1]["messages"] == old + [msg("user", "recent")]

        server.pause = True
        os.write(master, b"/compact\r")
        assert server.started.wait(3)
        os.write(master, b"\033[27u")
        wait_for(b"Compaction stopped")
        server.pause = False
        server.release.set()
        assert server.requests[-1]["messages"] == expected

        server.reason = "length"
        send("/compact", b"Generation ended with length")
        server.reason = "stop"
        for invalid, marker in [(" " * 10, b"Empty or oversized summary"),
                                ("x" * 4000, b"Empty or oversized summary")]:
            server.reply = invalid
            os.write(master, b"r")
            wait_for(marker)
        server.reply = summary
        os.write(master, b"ar")  # Invalid candidates cannot be accepted.
        wait_for(b"A accept")
        standard = {"model":"fixture", "stream":True, "messages":expected,
                    "chat_template_kwargs":{"reasoning_effort":"off"}}
        assert server.requests[-1] == standard
        os.write(master, b"s")
        wait_for(b"Enter regenerate")
        os.write(master, b"\033[200~Keep paths\nand test names\033[201~\r")
        wait_for(b"A accept")
        assert server.requests[-1] == {**standard, "messages":old + [
            msg("user", "fixture summary\n\nKeep paths\nand test names")]}
        os.write(master, b"r")
        wait_for(b"A accept")
        assert server.requests[-1] == standard
        os.write(master, b"a")
        wait_for(b"Compaction applied")
        server.reply = "next answer"
        send("next", b"Context 71/32768")
        assert server.requests[-1]["messages"] == initial + [
            msg("assistant", summary), msg("user", "recent"),
            msg("assistant", "recent answer", True), msg("user", "next")]
        assert "chat_template_kwargs" not in server.requests[-1]

        # Model selection requires no per-model compaction settings.
        models = config / "config" / "models.toml"
        original = models.read_text()
        updated = original.replace('model = "test"', 'model = "second"') + (
            f'[second]\nmodel = "fixture-2"\nendpoint = "http://127.0.0.1:{server.server_port}/v1"\n'
            'context = 4096\nmax_tokens = 256\n')
        models.write_text(updated)
        send("/reload", b"Reloaded configuration")
        count = len(server.requests)
        picker = send("/models", b"Enter switch")
        assert b"> second" in picker and b"4096 tokens   (current)" in picker
        os.write(master, b"\033[B")
        wait_for(b"> test")
        os.write(master, b"\033[A")
        wait_for(b"> second")
        os.write(master, b"\033[27u")
        send("/context", b"2 complete turns")
        send("/models", b"Enter switch")
        send("\033[B", b"Selected test.")
        send("/context", b"2 complete turns")
        assert len(server.requests) == count
        models.write_text(original)
        os.write(master, b"/quit\r")
        assert child.wait(timeout=3) == 0


def exercise_automatic(server, config):
    (config / "config" / "settings.toml").write_text(
        '[compaction]\nautomatic = true\ntrigger_percent = 90\n'
        'keep_recent_percent = 40\n[prompts]\ncompaction = "fixture summary"\n')
    models = config / "config" / "models.toml"
    models.write_text(models.read_text().replace("32768", "1000"))
    summary = "Progress: checked; next."
    result = (summary, 560, 12, 0, "stop")
    original = [{"role": "user", "content": "task"}, {"role": "assistant", "content": "first",
                                                       "reasoning_content": "checking"}]
    tail = [{"role": "user", "content": "recent"}, {"role": "assistant", "content": "second",
                                                    "reasoning_content": "checking"}]

    def check_request():
        assert server.requests[-1]["messages"] == original + [{"role": "user", "content": "fixture summary"}]
        assert server.requests[-1]["chat_template_kwargs"] == {"reasoning_effort": "off"}

    with terminal(str(config.parent), 120) as (master, child, wait_for, _):
        def submit(line):
            os.write(master, line.encode() + b"\r")

        def initial():
            server.requests.clear()
            server.script = [("first", 549, 4, 3, "stop")]
            submit("task")
            wait_for(b"Context 550/1000")

        def reset():
            submit("/new")
            wait_for(b"Sent 0   Received 0")
            initial()
            server.script = [("second", 799, 4, 3, "stop")]
            submit("recent")
            wait_for(b"Context 800/1000")

        initial()
        server.script = [("second", 899, 4, 3, "stop"), result]
        server.started.clear()
        server.release.clear()
        server.hold_thinking = True
        submit("recent")
        assert server.started.wait(3)
        wait_for(b"checking")
        os.write(master, b"draft in progress")
        wait_for(b"draft in progress")
        assert len(server.requests) == 2
        server.hold_thinking = False
        server.release.set()
        output = wait_for(b"A accept")
        assert b"Automatic compaction" in output
        assert len(server.requests) == 3
        check_request()
        os.write(master, b"a")
        wait_for(b"draft in progress")
        server.script = [("done", 400, 4, 3, "stop")]
        submit("")
        wait_for(b"Context 401/1000")
        assert server.requests[-1]["messages"] == [
            original[0], {"role": "assistant", "content": summary}, *tail,
            {"role": "user", "content": "draft in progress"}]

        # The draft would exceed the reserve before the threshold is reached.
        reset()
        draft = "blocked " * 50
        server.script = [result]
        submit(draft)
        output = wait_for(b"A accept")
        assert b"Draft held locally" in output
        check_request()
        os.write(master, b"\033[27u")
        wait_for(b"Discarded.")
        submit("")
        wait_for(b"exceeds the client window")
        assert len(server.requests) == 3, "Discard triggered a duplicate generation"
        os.write(master, b"\177" * len(draft))

        # A length stop at the output cap alone must not trigger compaction.
        reset()
        server.script = [("", 810, 128, 128, "length")]
        submit("retry me")
        wait_for(b"Context retained.")
        assert len(server.requests) == 3
        # Actual exhaustion keeps the submitted prompt exactly once.
        server.script = [("partial", 872, 128, 127, "length"), result]
        submit("continue")
        wait_for(b"A accept")
        assert len(server.requests) == 5
        kept = {"role": "user", "content": "retry me"}
        # The two interrupted messages and recent turn all fit the percentage.
        check_request()
        os.write(master, b"a")
        wait_for(b"No retained tool result to continue from")
        assert len(server.requests) == 5
        server.script = [("done", 410, 4, 3, "stop")]
        submit("finish")
        wait_for(b"Context 411/1000")
        assert server.requests[-1]["messages"] == [
            original[0], {"role": "assistant", "content": summary}, *tail, kept,
            {"role": "assistant", "content": "", "reasoning_content": "checking"},
            {"role": "user", "content": "continue"},
            {"role": "assistant", "content": "", "reasoning_content": "checking"},
            {"role": "user", "content": "finish"}]

        reset()
        server.script = [("above", 901, 4, 3, "stop"), ("x" * 4000, 850, 3, 0, "stop")]
        submit("last")
        wait_for(b"Empty or oversized summary")
        os.write(master, b"\033[27u")
        wait_for(b"Discarded.")
        submit("/context")
        wait_for(b"3 complete turns")
        assert len(server.requests) == 4

        # A lower threshold also works for one large turn, without a fixed cap.
        submit("/new")
        wait_for(b"Sent 0   Received 0")
        settings = config / "config" / "settings.toml"
        settings.write_text(settings.read_text().replace("trigger_percent = 90", "trigger_percent = 55"))
        submit("/reload")
        wait_for(b"Reloaded configuration")
        server.requests.clear()
        server.script = [("first", 549, 4, 3, "stop"), result]
        submit("task")
        wait_for(b"A accept")
        check_request()
        os.write(master, b"\033[27u")
        wait_for(b"Discarded.")
        server.script = [("second", 649, 4, 3, "stop"), result]
        submit("recent")
        wait_for(b"A accept")
        assert server.requests[-2]["messages"] == original + [{"role":"user","content":"recent"}]
        os.write(master, b"\033[27u")
        wait_for(b"Discarded.")

        # Unattended automatic compaction still validates and records the decision.
        submit("/new")
        wait_for(b"Sent 0   Received 0")
        settings.write_text(settings.read_text().replace("automatic = true",
                            "automatic = true\npreview_autocompact = false"))
        submit("/reload")
        wait_for(b"Reloaded configuration")
        server.script = [("first", 549, 4, 3, "stop"), result]
        submit("task")
        automatic = wait_for(b"Compaction applied")
        assert b"A accept" not in automatic and b"checked" not in automatic
        check_request()
        server.script = [("done", 330, 4, 3, "stop")]
        submit("next")
        wait_for(b"Context 331/1000")
        assert server.requests[-1]["messages"] == [original[0], {"role":"assistant","content":summary},
                                                  {"role":"user","content":"next"}]
        # Manual requests always go to review even with preview_autocompact off.
        server.script = [result]
        submit("/compact")
        wait_for(b"A accept")
        os.write(master, b"\033[27u")
        wait_for(b"Discarded.")
        server.script = [("third", 559, 4, 3, "stop"), ("x" * 4000, 560, 5, 0, "stop")]
        submit("last")
        wait_for(b"Empty or oversized summary")
        submit("/context")
        wait_for(b"2 complete turns")
        submit("/quit")
        assert child.wait(timeout=3) == 0
        log = max((config / "history").glob("*.jsonl"))
        events = list(map(json.loads, log.read_text().splitlines()))
        accepted, = [e for e in events if e["type"] == "accept"]
        assert accepted["automatic"] and not accepted["reviewed"]
        assert any(e["type"] == "answer" and e["text"] == summary for e in events)
        assert any(e["type"] == "summary_failed" for e in events)


def exercise_tool_checkpoint(server, config):
    (config / "config" / "settings.toml").write_text(
        '[tools]\nenabled = ["list"]\n'
        '[compaction]\nautomatic = true\ntrigger_percent = 95\n'
        'keep_recent_percent = 30\npreview_autocompact = false\n'
        '[prompts]\ncompaction = "fixture summary"\n')
    (config / "config" / "models.toml").write_text(
        '[general]\nmodel = "test"\n'
        f'[test]\nendpoint = "http://127.0.0.1:{server.server_port}/v1/"\n'
        'model = "fixture"\ncontext = 10000\nmax_tokens = 0\n')
    server.requests.clear()
    server.script = [
        ([("list", {"offset": 0})], 3000, 6, 0, "tool_calls"),
        ([("list", {"offset": 1})], 5000, 6, 0, "tool_calls"),
        ([("list", {"offset": 2})], 7000, 6, 0, "tool_calls"),
        ([("list", {"offset": 3})], 9440, 6, 0, "tool_calls"),
        ("Progress and next action.", 9700, 8, 0, "stop"),
        ("AUTO_CONTINUED", 120, 4, 0, "stop"),
    ]
    with terminal(str(config.parent), 120) as (master, child, wait_for, _):
        os.write(master, b"task\r")
        output = wait_for(b"AUTO_CONTINUED", timeout=10)
        assert b"Compaction applied" in output and b"Continue the task." not in output
        assert b"A accept" not in output
        assert len(server.requests) == 6, len(server.requests)
        summary = server.requests[4]
        assert "tools" not in summary
        assert summary["messages"][0] == {"role": "user", "content": "task"}
        assert len([m for m in summary["messages"] if m.get("tool_calls")]) == 1
        assert summary["messages"][2]["role"] == "tool"
        assert summary["messages"][-1] == {"role": "user", "content": "fixture summary"}
        resumed = server.requests[5]["messages"]
        assert resumed[0] == {"role": "user", "content": "task"}
        assert resumed[1] == {"role": "assistant", "content": "Progress and next action."}
        assert len([m for m in resumed if m.get("tool_calls")]) == 3
        assert len([m for m in resumed if m["role"] == "tool"]) == 3
        assert resumed[-1]["role"] == "tool"
        assert resumed[-2]["reasoning_content"] == "checking"
        os.write(master, b"/quit\r")
        assert child.wait(timeout=3) == 0
    saved_wire = server.wire[-6:]

    # Reopen the checkpointed session. The journal must reconstruct the
    # accepted summary, retained exchanges and completed continuation.
    server.script = [("REOPENED", 180, 4, 0, "stop")]
    with terminal(str(config.parent), 3500) as (master, child, wait_for, _):
        os.write(master, b"/history\r")
        wait_for(b"Project history")
        os.write(master, b"\r")
        wait_for(b"Request 6/6")
        os.write(master, b"\033OQ\033[D")
        wait_for(saved_wire[4])
        os.write(master, b"\033[27u")
        wait_for(b"R resume")
        os.write(master, b"r")
        wait_for(b"Session resumed")
        os.write(master, b"after reopen\r")
        wait_for(b"REOPENED")
        replayed = server.requests[-1]["messages"]
        assert replayed[:len(resumed)] == resumed
        assert replayed[-2:] == [
            {"role": "assistant", "content": "AUTO_CONTINUED", "reasoning_content": "checking"},
            {"role": "user", "content": "after reopen"},
        ]
        os.write(master, b"/quit\r")
        assert child.wait(timeout=3) == 0


def exercise_single_batch_checkpoint(server, config):
    (config / "config" / "settings.toml").write_text(
        '[tools]\nenabled = ["list"]\n'
        '[compaction]\nautomatic = true\ntrigger_percent = 94\n'
        'keep_recent_percent = 5\npreview_autocompact = false\n'
        '[prompts]\ncompaction = "fixture summary"\n')
    (config / "config" / "models.toml").write_text(
        '[general]\nmodel = "test"\n'
        f'[test]\nendpoint = "http://127.0.0.1:{server.server_port}/v1/"\n'
        'model = "fixture"\ncontext = 10000\nmax_tokens = 0\n')
    server.requests.clear()
    server.script = [
        ("first result", 6000, 6, 0, "stop"),
        ([("list", {"path": ".", "offset": 0}),
          ("list", {"path": ".", "offset": 1})], 9300, 6, 0, "tool_calls"),
        ("handoff", 3000, 6, 0, "stop"),
        ("AUTO_SINGLE_BATCH", 600, 6, 0, "stop"),
    ]
    with terminal(str(config.parent), 120) as (master, child, wait_for, _):
        os.write(master, b"prior\r")
        wait_for(b"first result")
        os.write(master, b"inspect both\r")
        wait_for(b"AUTO_SINGLE_BATCH", timeout=10)
        assert len(server.requests) == 4
        summary = server.requests[2]
        assert "tools" not in summary
        assert summary["messages"] == [
            {"role": "user", "content": "prior"},
            {"role": "assistant", "content": "first result", "reasoning_content": "checking"},
            {"role": "user", "content": "inspect both"},
            {"role": "user", "content": "fixture summary"},
        ]
        resumed = server.requests[3]["messages"]
        assert resumed[:3] == [
            {"role": "user", "content": "prior"},
            {"role": "assistant", "content": "handoff"},
            {"role": "user", "content": "inspect both"},
        ]
        assert len(resumed[3]["tool_calls"]) == 2
        assert resumed[3]["reasoning_content"] == "checking"
        assert [m["role"] for m in resumed[4:]] == ["tool", "tool"]
        os.write(master, b"/quit\r")
        assert child.wait(timeout=3) == 0


def exercise(server, home):
    config = Path(home) / ".keebcode"
    config.mkdir()
    (config / "config").mkdir()
    (config / "config" / "settings.toml").write_text("")
    (config / "config" / "models.toml").write_text(
        '[general]\nmodel = "test"\n'
        f'[test]\nendpoint = "http://127.0.0.1:{server.server_port}/v1/"\n'
        'model = "fixture"\nname = "Test model"\ncontext = 32768\nmax_tokens = 128\n'
        'thinking_levels = ["off", "low"]\nthinking_format = "chat_template_kwargs"\n'
    )

    def run(mode):
        return subprocess.run(
            [sys.argv[1], mode], capture_output=True, text=True, timeout=8,
            env={**os.environ, "HOME": home, "NO_PROXY": "*", "no_proxy": "*"},
        )

    result = run("--probe")
    assert result.returncode == 0 and not server.requests, result.stderr
    result = run("--smoke")
    assert result.returncode == 0, result.stderr
    assert server.requests == [{
        "model": "fixture", "stream": True, "max_tokens": 128,
        "messages": [{"role": "user", "content": "Reply with OK."}],
    }], server.requests
    assert 'Thinking "checking"' in result.stdout
    assert 'Answer "OK"' in result.stdout
    assert "Input 70 output 4" in result.stdout
    server.failure = True
    result = run("--smoke")
    assert result.returncode != 0 and "HTTP 400" in result.stderr, result.stderr
    assert len(server.requests) == 2, "Unexpected request or retry"
    server.requests.clear()
    server.failure = False
    exercise_terminal(server, home, 52, b"/quit")
    assert not server.requests
    exercise_terminal(server, home, 80, b"/exit")
    server.requests.clear()
    exercise_terminal(server, home, 121, b"/quit")
    server.requests.clear()
    exercise_selection(server, home, terminal)
    exercise_scrolling(server, home, terminal)
    exercise_windows(server, home)
    exercise_compaction(server, config)
    exercise_automatic(server, config)
    exercise_tool_checkpoint(server, config)
    exercise_single_batch_checkpoint(server, config)
    exercise_tools(server, config, terminal)
    exercise_queue(server, terminal)
    exercise_loops(server, terminal)
    exercise_history(server, terminal)
    exercise_snapshots(server, terminal)
    exercise_questions(server, home, terminal)
    exercise_approvals(server, home, terminal)
    exercise_skills(server, home, terminal)


@contextmanager
def chat_server():
    with HTTPServer(("127.0.0.1", 0), Chat) as server:
        server.wire = []
        server.requests = []
        server.script = []
        server.hold_thinking = False
        server.failure = False
        server.hold_tool = False
        server.interrupt_on = None
        server.interrupts = 0
        server.reply = "OK"
        server.reason = "stop"
        server.pause = False
        thread = threading.Thread(target=server.serve_forever)
        thread.start()
        try:
            yield server
        finally:
            server.shutdown()
            thread.join()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as home, chat_server() as server:
        exercise(server, home)
