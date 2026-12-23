"""Verify the transcript scroll region and the user's position during generation."""
import os
import termios
import threading


def exercise_scrolling(server, home, terminal):
    server.started = threading.Event()
    server.release = threading.Event()
    lines = "\n".join(f"detail {i:04d}" for i in range(1200))
    server.script = [(lines, 70, 4, 3, "stop"), ("final streamed line", 160, 4, 3, "stop")]
    with terminal(home, 120) as (master, child, wait_for, _):
        os.write(master, b"long answer\r")
        initial = wait_for(b"Context 71/32768")
        assert b"detail 1199" in initial
        assert b"\033[18;120H" in initial and "┃".encode() in initial
        up = b"\033[<64;6;7M"
        down = b"\033[<65;6;7M"
        os.write(master, up)
        moved = wait_for(b"3 lines below")
        assert b"\033[?2026h" in moved and b"\033[3;18r\033[3;1H\033[3L\033[r" in moved
        assert moved.count(b"detail ") == 3 and b"\033[2K" not in moved
        os.write(master, down)
        moved = wait_for(b"\033[3M\033[r")
        assert b"\033[3;18r\033[3;1H\033[3M\033[r" in moved
        assert b"detail " not in moved and b"\033[2J" not in moved

        # Drag from the bottom to the top, leaving the track horizontally.
        os.write(master, b"\033[<0;120;18M\033[<32;110;3M\033[<0;110;3m")
        top = wait_for(b"End to follow")
        assert b"detail 0000" in top and b"\033[3;120H" in top
        os.write(master, b"\033[<0;120;10M\033[<0;120;10m")
        middle = wait_for(b"End to follow")
        assert b"detail 05" in middle and b"\033[10;120H" in middle
        os.write(master, b"\033[<0;120;18M\033[<0;120;18m")
        wait_for(b"detail 1199")

        # Hold the response after thinking, scroll up, then finish the answer.
        server.hold_thinking = True
        os.write(master, b"continue\r")
        assert server.started.wait(3)
        following = wait_for(b"checking")
        assert b"\033[3;18r" in following and b"detail " not in following
        os.write(master, up * 3)
        wait_for(b"9 lines below")
        server.hold_thinking = False
        server.release.set()
        anchored = wait_for(b"Context 161/32768")
        assert b"14 lines below" in anchored and b"final streamed line" not in anchored, anchored
        assert b"\033[3;18r" not in anchored and b"detail " not in anchored
        os.write(master, b"\033[F")
        wait_for(b"final streamed line")

        # Resizing invalidates both the margins and the visible row cache.
        termios.tcsetwinsize(master, (32, 100))
        resized = wait_for(b"Thinking auto")
        assert b"final streamed line" in resized and b"\033[3;18r" not in resized
        assert b"\033[26;100H" in resized
        os.write(master, up)
        moved = wait_for(b"3 lines below")
        assert b"\033[3;26r" in moved
        os.write(master, b"/quit\r")
        assert child.wait(timeout=3) == 0
    server.requests.clear()
