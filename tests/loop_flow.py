"""Detect a streaming thought loop and repeated tool results without live inference."""
import json
import os
from pathlib import Path
import tempfile


def exercise_loops(server, terminal):
    with tempfile.TemporaryDirectory() as home:
        config = Path(home) / ".keebcode"
        (config / "config").mkdir(parents=True)
        (config / "config" / "models.toml").write_text(
            '[general]\nmodel = "test"\n[test]\nmodel = "fixture"\n'
            f'endpoint = "http://127.0.0.1:{server.server_port}/v1"\n'
            'context = 32768\nmax_tokens = 512\n')
        (config / "config" / "settings.toml").write_text(
            '[tools]\nenabled = ["list"]\n[prompts]\ncompaction = "summarize"\n')
        server.requests.clear()
        server.wire.clear()
        with terminal(home, 120) as (master, child, wait_for, _):
            server.interrupt_on = "content"
            pieces = ["I will inspect the result. ", "I'm " * 16, "I'm " * 8, "I'm " * 8]
            server.script = [("unreachable", 300, 120, 120, "stop", pieces),
                             ("recovered", 400, 10, 3, "stop")]
            os.write(master, b"start task\r")
            wait_for(b"Loop Detected")
            wait_for(b"recovered")
            assert server.interrupts >= 1
            assert server.requests[1]["messages"] == [
                {"role": "user", "content": "start task"}]
            assert server.requests[1] == server.requests[0], "Retry keeps exact request options"

            server.script = [([("list", {"path": "."})], 500, 10, 3,
                              "tool_calls", ["completed thought"]),
                             ("unreachable", 550, 120, 120, "stop", pieces),
                             ("tool recovered", 600, 10, 3, "stop")]
            os.write(master, b"check directory\r")
            wait_for(b"tool recovered")
            messages = server.requests[-1]["messages"]
            assert messages[-3] == {"role": "user", "content": "check directory"}
            assert messages[-2]["role"] == "assistant"
            assert messages[-2]["reasoning_content"] == "completed thought"
            assert len(messages[-2]["tool_calls"]) == 1
            assert messages[-1]["role"] == "tool"
            assert "".join(pieces) not in json.dumps(messages)

            calls = [("list", {"path": "."})] * 4
            server.script = [(calls, 650, 10, 3, "tool_calls"),
                             ("same tool retry", 700, 10, 3, "stop")]
            os.write(master, b"repeat directory\r")
            wait_for(b"same tool retry")
            messages = server.requests[-1]["messages"]
            assert len(messages[-5]["tool_calls"]) == 4
            assert all(message["role"] == "tool" for message in messages[-4:])
            assert all(message["content"] == messages[-4]["content"]
                       for message in messages[-4:])
            assert messages[-6] == {"role": "user", "content": "repeat directory"}

            before_second_loop = len(server.requests)
            server.script = [("unreachable", 750, 120, 120, "stop", pieces),
                             ("unreachable again", 800, 120, 120, "stop", pieces),
                             ("must not run", 850, 10, 3, "stop")]
            os.write(master, b"twice\r")
            wait_for(b"Loop repeated after retry")
            assert len(server.requests) == before_second_loop + 2
            assert server.requests[-1]["messages"][-1] == {"role": "user", "content": "twice"}

            os.write(master, b"/quit\r")
            assert child.wait(timeout=3) == 0

        path, = (config / "history").glob("*.jsonl")
        log = [json.loads(line) for line in path.read_bytes().splitlines()]
        assert sum(e["type"] == "loop_detected" for e in log) == 1
        assert sum(e["type"] == "loop_omitted" for e in log) == 5
        assert "".join(pieces) in "".join(e.get("text", "") for e in log
                                         if e["type"] == "thinking")
        with terminal(home, 120) as (master, child, wait_for, _):
            os.write(master, b"/history\r")
            wait_for(b"Project history")
            os.write(master, b"r")
            wait_for(b"Loop Detected")
            assert len(server.requests) == before_second_loop + 2
            os.write(master, b"/quit\r")
            assert child.wait(timeout=3) == 0
