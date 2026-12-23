"""A cancelled first turn must survive both a restart and repeated resumes."""
import json
import os
from pathlib import Path
import tempfile


def exercise_snapshots(server, terminal):
    with tempfile.TemporaryDirectory() as home:
        config = Path(home) / ".keebcode"
        config.mkdir()
        (config / "config").mkdir()
        (config / "config" / "models.toml").write_text(
            '[general]\nmodel = "test"\n[test]\nmodel = "fixture"\n'
            f'endpoint = "http://127.0.0.1:{server.server_port}/v1"\n'
            'context = 32768\nmax_tokens = 512\n')
        (config / "config" / "settings.toml").write_text('[tools]\nenabled = ["shell"]\n')
        server.requests.clear()
        server.wire.clear()
        work = Path(home) / "work"
        batch = [("shell", {"command": "echo once >> counter; echo first"}),
                 ("shell", {"command": "echo started; sleep 20"}),
                 ("shell", {"command": "touch unexpected"})]
        server.script = [([("shell", {"command": "echo begin"})], 500, 20, 1, "stop"),
                         (batch, 8000, 40, 1, "stop")]

        def submit(text):
            os.write(master, text.encode() + b"\r")

        def resume():
            submit("/history")
            wait_for(b"Project history")
            os.write(master, b"r")
            wait_for(b"Session resumed.")

        def user(text):
            return {"role": "user", "content": text}

        with terminal(home, 150) as (master, child, wait_for, _):
            submit("original task")
            wait_for(b"  started\033[K")
            submit("preserve this correction")
            wait_for(b"Steering after batch")
            os.write(master, b"\033[27u")
            wait_for(b"Context retained.")
            submit("/pin stable")
            wait_for(b"Pinned after")
            submit("/quit")
            assert child.wait(timeout=3) == 0

        log, = (config / "history").glob("*.jsonl")
        initial = log.read_bytes()
        events = [json.loads(line) for line in initial.splitlines()]
        pause = next(e for e in events if e["type"] == "turn_end")
        assert pause["retained"] and pause["totals"]["context"] > 8000
        saved = [e for e in events if e["type"] == "tool_result"]
        assert len(saved) == 3 and saved[-1]["cancelled"]
        prefix = server.requests[1]["messages"].copy()
        prefix.insert(1, user("stable"))
        calls = next(e["calls"] for e in events if e["type"] == "tool_batch" and e["request"] == 2)
        prefix.append({"role": "assistant", "content": "", "reasoning_content": "checking", "tool_calls": [
            {"id": call["id"], "type": "function",
             "function": {"name": call["name"], "arguments": call["arguments"]}} for call in calls[:2]]})
        prefix.extend({"role": "tool", "tool_call_id": call["id"], "content": result["text"]}
                      for call, result in zip(calls, saved[1:]))
        prefix.append(user("preserve this correction"))
        for i in range(2):
            with terminal(home, 150) as (master, child, wait_for, _):
                resume()
                assert len(server.requests) == i + 2
                server.script = [("finished", 8500, 10, 3, "stop")]
                submit("continue")
                wait_for(b"Context 8507/32768")
                prefix.append(user("continue"))
                assert server.requests[-1]["messages"] == prefix
                prefix.append({"role": "assistant", "content": "finished", "reasoning_content": "checking"})
                submit("/quit")
                assert child.wait(timeout=3) == 0
        assert log.read_bytes().startswith(initial)
        assert (work / "counter").read_text() == "once\n" and not (work / "unexpected").exists()

        # Reproduce a first turn lost by the previous recorder, followed by
        # a real request with empty history. F2 must still show what was sent.
        old = [json.loads(line) for line in log.read_bytes().splitlines()]
        omitted = []
        for item in old:
            if item["type"] == "pin":
                continue
            item["id"] = len(omitted) + 1
            item.pop("snapshot", None)
            item.pop("retained", None)
            if item["type"] == "options":
                options = item["id"]
            if item["type"] == "request":
                item.update(through_id=item["id"]-1, options_id=options)
            omitted.append(item)
            if item["request"] == 3 and item["type"] == "session_end":
                break
        log.write_text("".join(json.dumps(item) + "\n" for item in omitted))
        expected = prefix[:-2]
        expected.pop(1)  # There was no pin in the old session.
        with terminal(home, 3500) as (master, child, wait_for, _):
            submit("/history")
            wait_for(b"Project history")
            submit("")
            wait_for(b"Request 3/3")
            os.write(master, b"\033OQ")
            wait_for(b'"messages":[{"content":"continue","role":"user"}]')
            os.write(master, b"\033[27u")
            wait_for(b"R resume")
            os.write(master, b"r")
            wait_for(b"Session resumed.")
            server.script = [("back", 8800, 10, 3, "stop")]
            submit("again")
            wait_for(b"Context 8807/32768")
            assert server.requests[-1]["messages"] == expected + [user("again")]
            submit("/quit")
            assert child.wait(timeout=3) == 0

        # Simulate process loss while the second call is running. The first
        # result survives. Neither the active nor the unstarted call is sent.
        cut = next(i for i, item in enumerate(events)
                   if item["type"] == "tool_call" and item["request"] == 2 and item["index"] == 1)
        log.write_bytes(b"".join(initial.splitlines(keepends=True)[:cut+1]))
        with terminal(home, 150) as (master, child, wait_for, _):
            resume()
            server.failure = True
            submit("check files")
            wait_for(b"Context retained.")
            server.failure = False
            server.script = [("back", 8300, 10, 3, "stop")]
            submit("resume")
            wait_for(b"Context 8307/32768")
            messages = server.requests[-1]["messages"]
            assert messages[:-4] == server.requests[1]["messages"]
            assert messages[-4]["tool_calls"] == prefix[4]["tool_calls"][:1]
            assert messages[-3] == prefix[5]
            assert messages[-2:] == [user("check files"), user("resume")]
            assert (work / "counter").read_text() == "once\n" and not (work / "unexpected").exists()
            submit("/quit")
            assert child.wait(timeout=3) == 0
