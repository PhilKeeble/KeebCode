"""Check the interactive question tool and its exact continuation."""
import json
import os
from pathlib import Path
import shutil
import threading


def exercise_questions(server, home, terminal):
    root = Path(home) / "questions"
    config = root / ".keebcode" / "config"
    config.mkdir(parents=True)
    source = Path(home) / ".keebcode" / "config"
    shutil.copyfile(source / "models.toml", config / "models.toml")
    (config / "settings.toml").write_text(
        '[tools]\nenabled = ["ask_user","shell"]\n'
        '[history]\nenabled = true\nflush_interval_ms = 1\n')
    server.requests.clear()
    question = "Which file should I edit?\nPlease use the path from your project."
    server.script = [
        ([("ask_user", {"question": question})], 90, 5, 2, "tool_calls"),
        ("Understood.", 120, 5, 2, "stop"),
        ([("ask_user", {"question": "Second?"}),
          ("shell", {"command": "echo must-not-run > danger.txt"})], 90, 5, 2, "tool_calls"),
        ("Batch rejected.", 120, 5, 2, "stop"),
        ([("ask_user", {"question": "Cancelled?"})], 90, 5, 2, "tool_calls"),
        ("New turn.", 120, 5, 2, "stop"),
    ]
    with terminal(str(root), 80, rows=24) as (master, child, wait_for, _):
        def submit(text):
            os.write(master, text.encode() + b"\r")

        submit("Do the first task")
        shown = wait_for(b"Please use the path from your project.")
        assert b"? Which file should I edit?" in shown
        assert b"38;2;255;140;186m  ? Which file should I edit?" in shown
        assert len(server.requests) == 1
        submit("/approve off")
        wait_for(b"Shell auto")
        assert len(server.requests) == 1
        submit("/approve on")
        wait_for(b"Shell approval on")
        answer = "Use src/main.cpp\nKeep the name\nUse the current style\nThen continue"
        os.write(master, b"Use src/main.cpp\033[13;2uKeep the name\033[13;2u"
                         b"Use the current style\033[13;2uThen continue")
        expanded = wait_for(b"Then continue")
        assert b"Use src/main.cpp" in expanded and b"Keep the name" in expanded
        os.write(master, b"\r")
        wait_for(b"Understood.")
        assert server.requests[1]["messages"] == [
            {"role": "user", "content": "Do the first task"},
            {"role": "assistant", "content": "", "reasoning_content": "checking",
             "tool_calls": [{"id": "call_0", "type": "function", "function": {
                 "name": "ask_user", "arguments": json.dumps({"question": question})}}]},
            {"role": "tool", "tool_call_id": "call_0", "content":
             json.dumps({"answer": answer, "status": "answered"}, separators=(",", ":")).replace("\\n", "\\u000a")},
        ]
        assert len(server.requests[0]["tools"]) == 2
        assert server.requests[0]["tools"][0]["function"] == {
            "name": "ask_user",
            "description": "Ask the user one clarifying question and pause until they answer. Use when an answer is needed to continue.",
            "parameters": {"type": "object", "properties": {"question": {"type": "string"}},
                           "required": ["question"]},
        }
        submit("Try a mixed batch")
        wait_for(b"Batch rejected.")
        assert not (root / "work" / "danger.txt").exists()
        results = [m for m in server.requests[3]["messages"] if m["role"] == "tool"][-2:]
        assert len(results) == 2 and all("must be the only call" in m["content"] for m in results), results
        submit("Ask again")
        wait_for(b"? Cancelled?")
        os.write(master, b"\033[27u")
        wait_for(b"Context retained")
        submit("After cancel")
        wait_for(b"New turn.")
        assert "Cancelled?" not in json.dumps(server.requests[-1]["messages"])

        # A question can take over the input while a queued message is being edited.
        server.started = threading.Event()
        server.release = threading.Event()
        server.hold_thinking = True
        server.script = [
            ([("ask_user", {"question": "Which colour?"})], 140, 5, 2, "tool_calls"),
            ("Colour confirmed.", 180, 5, 2, "stop"),
            ("Queue received.", 200, 5, 2, "stop"),
        ]
        submit("Pick a colour")
        assert server.started.wait(3)
        submit("next task")
        os.write(master, b"local draft\033[A\001edited task")
        wait_for(b"edited task")
        server.hold_thinking = False
        server.release.set()
        wait_for(b"? Which colour?")
        os.write(master, b"blue\033[A\r")
        wait_for(b"Esc send original")
        assert server.requests[-1]["messages"][-1] == {
            "role": "tool", "tool_call_id": "call_0", "content": '{"answer":"blue","status":"answered"}'}
        os.write(master, b"\r")
        restored = wait_for(b"Queue received.")
        assert b"local draft" in restored
        assert server.requests[-1]["messages"][-1] == {"role": "user", "content": "edited task"}

    resume = Path(home) / "question_resume"
    resumed_config = resume / ".keebcode" / "config"
    resumed_config.mkdir(parents=True)
    shutil.copyfile(config / "models.toml", resumed_config / "models.toml")
    shutil.copyfile(config / "settings.toml", resumed_config / "settings.toml")
    server.requests.clear()
    server.script = [
        ([("ask_user", {"question": "Resume this question?"})], 90, 5, 2, "tool_calls"),
        ("Resumed answer.", 120, 5, 2, "stop"),
    ]
    with terminal(str(resume), 80) as (master, child, wait_for, _):
        os.write(master, b"save a question\r")
        wait_for(b"? Resume this question?")
        os.write(master, b"\004")
        assert child.wait(timeout=3) == 0
    assert len(server.requests) == 1
    with terminal(str(resume), 80) as (master, child, wait_for, _):
        os.write(master, b"/history\r")
        wait_for(b"Project history")
        os.write(master, b"r")
        wait_for(b"? Resume this question?")
        assert len(server.requests) == 1
        os.write(master, b"Yes\r")
        wait_for(b"Resumed answer.")
        assert server.requests[1]["messages"][-1] == {
            "role": "tool", "tool_call_id": "call_0",
            "content": json.dumps({"answer": "Yes", "status": "answered"}, separators=(",", ":")),
        }
