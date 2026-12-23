"""Exercise the native Windows provider path without contacting a model."""
import json
import os
from contextlib import contextmanager
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import shutil
import subprocess
import sys
import threading


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *_args):
        pass

    def do_GET(self):
        assert self.path == "/v1/models", self.path
        self.server.calls.append(("GET", self.headers.get("Authorization")))
        body = b'{"data":[{"id":"fixture"}]}'
        self.send_response(200)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_POST(self):
        assert self.path == "/v1/chat/completions", self.path
        body = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        self.server.calls.append(("POST", self.headers.get("Authorization"), body))
        if self.server.reject:
            payload = b'{"error":"fixture denied"}'
            self.send_response(401)
        else:
            events = [
                {"choices": [{"delta": {"reasoning_content": "thinking"}}]},
                {"choices": [{"delta": {"content": "OK"}, "finish_reason": "stop"}]},
                {"choices": [], "usage": {"prompt_tokens": 5, "completion_tokens": 2}},
            ]
            payload = b"".join(b"data: " + json.dumps(event).encode() + b"\n\n" for event in events)
            payload += b"data: [DONE]\n\n"
            self.send_response(200)
        self.send_header("Content-Length", str(len(payload)))
        self.end_headers()
        self.wfile.write(payload)


@contextmanager
def fixture(binary):
    root = Path(binary).parent / "windows-http-fixture"
    root.mkdir(exist_ok=True)
    try:
        yield root
    finally:
        shutil.rmtree(root)


def main(binary):
    with fixture(binary) as root:
        server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        server.calls = []
        server.reject = False
        worker = threading.Thread(target=server.serve_forever, daemon=True)
        worker.start()
        try:
            home = root / "user"
            config = home / ".keebcode" / "config"
            config.mkdir(parents=True)
            shutil.copyfile(Path(__file__).parent / "fixtures/config/settings.toml", config / "settings.toml")
            (config / "models.toml").write_text(
                '[general]\nmodel = "hosted"\n\n[hosted]\nmodel = "fixture"\n'
                f'endpoint = "http://127.0.0.1:{server.server_port}/v1"\n'
                'api_key = "test-key"\ncontext = 32768\nmax_tokens = 128\n', encoding="utf-8")
            env = {**os.environ, "USERPROFILE": str(home)}

            def run(mode):
                return subprocess.run([binary, mode], cwd=root, env=env, capture_output=True,
                                      text=True, encoding="utf-8", timeout=10)

            probe = run("--probe")
            assert probe.returncode == 0 and 'Model "fixture"' in probe.stdout, probe
            success = run("--smoke")
            assert success.returncode == 0, success
            assert 'Thinking "thinking"' in success.stdout, success.stdout
            assert 'Answer "OK"' in success.stdout, success.stdout
            assert "Input 5 output 2" in success.stdout, success.stdout
            assert [call[:2] for call in server.calls] == [
                ("GET", "Bearer test-key"), ("GET", "Bearer test-key"),
                ("POST", "Bearer test-key")], server.calls
            assert server.calls[-1][2]["model"] == "fixture", server.calls
            server.reject = True
            denied = run("--smoke")
            assert (denied.returncode == 1 and "HTTP 401" in denied.stderr and
                    "fixture denied" in denied.stderr), denied
        finally:
            server.shutdown()
            server.server_close()
            worker.join(timeout=3)


if __name__ == "__main__":
    main(sys.argv[1])
