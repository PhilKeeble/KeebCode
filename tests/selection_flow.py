"""Exercise drag selection, scrolling and clipboard writes through a real PTY."""
from base64 import b64encode
import os


def exercise_selection(server, home, terminal):
    def copy(keys, text):
        os.write(master, keys)
        wait_for(b"\033]52;c;" + b64encode(text.encode()) + b"\a")

    def drag(x1, y1, x2, y2):
        os.write(master, f"\033[<0;{x1};{y1}M\033[<32;{x2};{y2}M\033[<0;{x2};{y2}m".encode())

    right = b"\033[<2;6;6M\033[<2;6;6m"
    pink = b"\033[38;2;27;12;32;48;2;246;169;218m"
    with terminal(home, 80) as (master, child, wait_for, startup):
        assert b"\033[?1002h" in startup
        lines = "\n".join(f"row {i:02d} details" for i in range(20))
        os.write(master, b"\033[200~/mark " + lines.encode() + b"\033[201~\r")
        wait_for(b"row 19 details")
        drag(3, 5, 8, 5)
        wait_for(pink + b"row 07")
        os.write(master, b"\033[<64;5;5M")
        scrolled = wait_for(b"3 lines below")
        # The highlighted row moves from 5 to 8 with the existing cells.
        assert b"\033[3;18r\033[3;1H\033[3L\033[r" in scrolled
        assert b"row 07" not in scrolled and b"row 02 details" in scrolled
        os.write(master, b"\033[5~")
        wait_for(b"10 lines below")
        copy(b"\003", "row 07")
        # After copying, a second Ctrl+C and an empty right-click must leave the TUI running.
        os.write(master, b"\003" + right + b"\033[F")
        wait_for(b"row 19 details")
        drag(8, 6, 3, 5)
        copy(right, "row 07 details\nrow 08")

        # Scrolling during a drag extends the selection. A released selection
        # still copies correctly after the selected rows scroll out of view.
        os.write(master, b"\033[<0;8;17M\033[<32;3;17M\033[<64;3;17M")
        wait_for(pink + b"row 16 details")
        os.write(master, b"\033[<0;3;17m")
        copy(b"\003", "row 16 details\nrow 17 details\nrow 18 details\nrow 19")
        drag(3, 3, 8, 3)
        wait_for(pink + b"row 02")
        os.write(master, b"\033[F")
        wait_for(b"row 19 details")
        copy(right, "row 02")

        os.write(master, b"/new\r")
        wait_for(b"Start a conversation")
        text = "a" * 75 + "界b\nlast"
        os.write(master, b"\033[200~" + text.encode() + b"\033[201~")
        wait_for(b"last")
        drag(5, 20, 8, 22)
        copy(b"\033[99;5u", text)
        assert not server.requests
        os.write(master, b"\001")
        wait_for(pink + b"last")
        copy(b"\003", text)
        os.write(master, b"\033[97;5u\177")
        wait_for(b"\033[20;5H")
        os.write(master, b"old\ntext\nwith\nmore\nlines\001\033[3~")
        wait_for(b"\033[20;5H")
        os.write(master, b"old\001\033[200~new\ntext\033[201~")
        wait_for(b"text")
        os.write(master, b"\001")
        copy(right, "new\ntext")
        os.write(master, b"\001/quit\r")
        assert child.wait(timeout=3) == 0
        assert not server.requests
