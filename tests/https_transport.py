"""Exercise certificate verification, bearer headers and HTTPS streaming."""
import json
import os
from contextlib import contextmanager
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import shutil
import ssl
import subprocess
import sys
import tempfile
import threading


class Server(ThreadingHTTPServer):
    def handle_error(self, *_args):
        # The rejected TLS client can close before an HTTP request is read.
        pass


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
            self.send_header("Content-Length", str(len(payload)))
            self.end_headers()
            self.wfile.write(payload)
            return
        events = [
            {"choices": [{"delta": {"reasoning_content": "checking"}}]},
            {"choices": [{"delta": {"content": "OK"}, "finish_reason": "stop"}]},
            {"choices": [], "usage": {"prompt_tokens": 5, "completion_tokens": 2}},
        ]
        payload = b"".join(b"data: " + json.dumps(event).encode() + b"\n\n" for event in events)
        payload += b"data: [DONE]\n\n"
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.send_header("Content-Length", str(len(payload)))
        self.end_headers()
        for start in range(0, len(payload), 17):
            self.wfile.write(payload[start:start + 17])
            self.wfile.flush()


def invoke(binary, home):
    env = {**os.environ, "HOME": str(home)}
    return subprocess.run([binary, "--smoke"], env=env, text=True, capture_output=True, timeout=10)


@contextmanager
def trusted(certificate):
    # CTest runs as root in the disposable build stage. Its trust store is not
    # copied into the final image, which is built from the clean base stage.
    target = Path(f"/usr/local/share/ca-certificates/keebcode-test-{os.getpid()}.crt")
    assert not target.exists(), target
    shutil.copyfile(certificate, target)
    try:
        subprocess.run(["update-ca-certificates"], check=True, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL, timeout=10)
        yield
    finally:
        target.unlink()
        subprocess.run(["update-ca-certificates"], check=True, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL, timeout=10)


def main(binary):
    with tempfile.TemporaryDirectory() as root:
        root = Path(root)
        certificate, key = root / "server.crt", root / "server.key"
        subprocess.run([
            "openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
            "-days", "1", "-keyout", str(key), "-out", str(certificate),
            "-subj", "/CN=localhost", "-addext", "subjectAltName=DNS:localhost",
        ], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=10)
        server = Server(("127.0.0.1", 0), Handler)
        server.calls = []
        server.reject = False
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(certificate, key)
        server.socket = context.wrap_socket(server.socket, server_side=True)
        worker = threading.Thread(target=server.serve_forever, daemon=True)
        worker.start()
        try:
            home = root / "home"
            config = home / ".keebcode" / "config"
            config.mkdir(parents=True)
            shutil.copyfile(Path(__file__).parent / "fixtures/config/settings.toml", config / "settings.toml")
            (config / "models.toml").write_text(
                f'[general]\nmodel = "hosted"\n\n[hosted]\nmodel = "fixture"\n'
                f'endpoint = "https://localhost:{server.server_port}/v1"\n'
                'api_key = "test-key"\ncontext = 32768\nmax_tokens = 128\n', encoding="utf-8")
            untrusted = invoke(binary, home)
            assert untrusted.returncode == 1 and "certificate" in untrusted.stderr.lower(), untrusted
            assert not server.calls, server.calls

            with trusted(certificate):
                success = invoke(binary, home)
                assert success.returncode == 0, success
                assert 'Thinking "checking"' in success.stdout, success.stdout
                assert 'Answer "OK"' in success.stdout, success.stdout
                assert "Input 5 output 2" in success.stdout, success.stdout
                assert [call[:2] for call in server.calls] == [
                    ("GET", "Bearer test-key"), ("POST", "Bearer test-key")], server.calls
                assert server.calls[-1][2]["model"] == "fixture", server.calls

                server.reject = True
                denied = invoke(binary, home)
                assert denied.returncode == 1, denied
                assert "HTTP 401" in denied.stderr and "fixture denied" in denied.stderr, denied
                assert server.calls[-1][:2] == ("POST", "Bearer test-key"), server.calls

                models = config / "models.toml"
                models.write_text(models.read_text().replace("https://localhost:", "https://127.0.0.1:"))
                mismatched = invoke(binary, home)
                assert mismatched.returncode == 1 and "certificate" in mismatched.stderr.lower(), mismatched
        finally:
            server.shutdown()
            server.server_close()
            worker.join(timeout=3)


if __name__ == "__main__":
    main(sys.argv[1])
