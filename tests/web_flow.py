"""Check the C++ web tools' exact wire format with the loopback HTTPS fixture."""
import gzip
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
import re
import threading
import time
from unittest.mock import patch

from loopback import chat_server, terminal


NAMES = ["page", "redirect", "binary", "hang", "blocked"] + [str(i) for i in range(6, 12)]
URL = "https://docs.example/"
QUERY = {"query": "C++ & café"}
DDG = "html.duckduckgo.com"
BING = "www.bing.com"
ENCODED = "C%2B%2B%20%26%20caf%C3%A9"
PATH = "/html/?q=" + ENCODED
FALLBACK = ["backup"] + [str(i) for i in range(2, 12)]
DEFAULT_HEADERS = [("User-Agent", "KeebCode/0.1")]
# Deliberately unsorted. Both libcurl defaults are overridden in the middle.
SEARCH_HEADERS = [
    ("X-Zeta", "a=b #1"), ("Accept", "text/html, */*;q=0.8"),
    ("User-Agent", "KeebCodeTest/2.0 (docs #1)"), ("accept-encoding", "gzip"),
    ("Accept-Language", "en-GB,en;q=0.9"), ("X.Trace", 'value "with quotes"'),
]
FETCH_HEADERS = [
    ("X-Page", "first"), ("User-Agent", "KeebCodeTest/3.0"), ("aCcEpT", "text/html"),
    ("Accept-Encoding", "gzip"), ("X-Detail", "last"),
]
PREFER_MARKDOWN = "text/markdown, text/html;q=0.9, */*;q=0.1"
PREFIX = "<html>\r\n" + "x" * 2009
TAIL = "🌐 <b>raw &amp; text</b>\r\n</html>"
PARSED_PREFIX = "# Example\n\n" + "y" * 2006
PARSED_TAIL = "🌐 <x>\n\n```\nif (a < b) {\n    run();\n}\n```"
MARKDOWN = "# Reference\r\n\r\nUse <code>exact</code> text.\r\n"


class Page(BaseHTTPRequestHandler):
    def do_GET(self):
        self.server.requests.append((self.headers["Host"], self.path))
        assert not self.headers.get("Authorization") and not self.headers.get("Cookie")
        expected = [("Host", self.headers["Host"])]
        search = self.headers["Host"] in (DDG, BING)
        fields = list(self.server.search_headers if search else self.server.fetch_headers)
        overrides = {name.lower() for name, _ in fields}
        if not search and self.path not in self.server.raw_paths and "accept" not in overrides:
            fields.append(("Accept", PREFER_MARKDOWN))
            overrides.add("accept")
        if "accept" not in overrides:
            expected.append(("Accept", "*/*"))
        if "accept-encoding" not in overrides:
            assert "gzip" in self.headers["Accept-Encoding"]
            expected.append(("Accept-Encoding", self.headers["Accept-Encoding"]))
        assert list(self.headers.raw_items()) == expected + fields, self.headers
        status = 200
        content_type = None
        if self.headers["Host"] == DDG:
            self.server.search_starts.append(time.monotonic())
            assert self.path.startswith("/html/?q=")
            query = self.path.removeprefix("/html/?q=")
            if query in (ENCODED, "short", "formats"):
                names = NAMES[:1] if query == "short" else NAMES
                if query == "formats":
                    names = ["page", "empty-page", "fragment", "6", "7", "8", "9", "boundary", "invalid"]
                body = "".join(
                    '<div class="result results_links results_links_deep web-result ">'
                    '<div class="links_main links_deep result__body"><h2 class="result__title">'
                    '<a rel="nofollow" class="result__a" href="//duckduckgo.com/l/?uddg='
                    f'https%3A%2F%2Fdocs.example%2F{name}&amp;rut=abc">The {name}</a></h2>'
                    '<a class="result__snippet">Description &amp; <b>details</b></a></div></div>'
                    for name in names).encode()
                body += b'<form action="/html/" method="post"><input value="Next"></form>'
            elif query == "captcha%20" + ENCODED:
                status, body = 202, b'<form id="challenge-form" action="/anomaly.js">Challenge</form>'
            elif query == "empty":
                body = b'<div class="no-results">No results</div>'
            elif query == "unknown":
                body = b'<html>A page about CAPTCHAs</html>'
            elif query == "big":
                body = b"x" * (2 * 1024 * 1024 + 1)
            elif query in ("403", "429", "503"):
                status, body = int(query), b"private server error"
            elif query == "both":
                body = b'<div class="anomaly-modal__title">Challenge</div>'
            else:
                self.send_error(404)
                return
        elif self.headers["Host"] == BING:
            if self.path == "/search?q=both&count=10":
                status, body = 429, b"private server error"
            else:
                body = "".join(
                    f'<li class="b_algo"><h2><a href="{URL}{name}">The {name}</a></h2>'
                    '<p>Description &amp; details</p></li>' for name in FALLBACK).encode()
                body += b'<a class="sb_pagN" href="/search?q=test&amp;first=2">Next</a>'
        elif self.path == "/blocked":
            status, body = 429, b"private server error"
        elif self.path in ("/10", "/backup"):
            body = b"last result"
        elif self.path == "/page":
            body = (PREFIX + TAIL).encode()
        elif self.path == "/empty-page":
            content_type = "text/html"
            body = b"<script>payload</script><nav>unrelated</nav>"
        elif self.path == "/fragment":
            content_type = "application/xhtml+xml"
            body = b"<p>One &amp; two</p>"
        elif self.path == "/boundary":
            content_type = "text/html"
            tail = b"</script><main>Exact bound</main>"
            body = b"<script>".ljust(4 * 1024 * 1024 - len(tail), b"x") + tail
        elif self.path == "/invalid":
            content_type = "text/html"
            body = b"<main>bad \x80</main>"
        elif self.path == "/6":
            content_type = "Text/HTML; charset=utf-8"
            body = ("<head><style>" + "junk" * 5000 + "</style></head><main><h1>Example</h1>"
                    "<p>" + "y" * 2006 + "🌐 &lt;x&gt;</p><pre>if (a &lt; b) {\n    run();\n}</pre></main>").encode()
        elif self.path == "/7":
            content_type = "text/markdown; charset=utf-8"
            body = MARKDOWN.encode()
        elif self.path == "/8":
            content_type = "text/plain"
            body = b"<html><b>literal</b></html>"
        elif self.path == "/9":
            content_type = "text/html"
            body = b"x" * (4 * 1024 * 1024 + 1)
        elif self.path == "/redirect":
            body = b"not a result"
            self.send_response(302)
            self.send_header("Location", URL + "other")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        elif self.path == "/binary":
            body = b"abc\0def"
        elif self.path == "/hang":
            self.server.waiting.set()
            self.connection.settimeout(5)
            try:
                assert not self.connection.recv(1)
            except ConnectionResetError:
                pass  # A cancelled TLS transfer can reset the socket instead of sending EOF.
            self.server.cancelled.set()
            return
        else:
            self.send_error(404)
            return
        data = gzip.compress(body)
        self.send_response(status)
        if content_type:
            self.send_header("Content-Type", content_type)
        self.send_header("Content-Encoding", "gzip")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)


class LocalFixture(BaseHTTPRequestHandler):
    # No forwarding. Only the three fixture hosts exist inside this offline build.
    def do_CONNECT(self):
        assert self.path in (DDG + ":443", BING + ":443", "docs.example:443")
        assert "X-Zeta" not in self.headers and "User-Agent" not in self.headers
        self.send_response(200)
        self.end_headers()
        with self.server.context.wrap_socket(self.connection, server_side=True) as stream:
            Page(stream, self.client_address, self.server)


def exercise_web(home, context):
    with ThreadingHTTPServer(("127.0.0.1", 0), LocalFixture) as web, chat_server() as chat:
        web.context = context
        web.requests = []
        web.search_starts = []
        web.search_headers = web.fetch_headers = DEFAULT_HEADERS
        web.raw_paths = {"/page"}
        web.waiting = threading.Event()
        web.cancelled = threading.Event()
        worker = threading.Thread(target=web.serve_forever)
        worker.start()
        try:
            env = {"https_proxy": f"http://127.0.0.1:{web.server_port}", "no_proxy": "127.0.0.1"}
            with patch.dict(os.environ, env):
                check_session(home, web, chat)
                check_routes(home, web, chat)
                check_interval(home, web, chat)
                check_formats(home, web, chat)
                assert all(b"KeebCodeTest" not in wire and b"X-Zeta" not in wire for wire in chat.wire)
                assert all(b"web_search_interval_seconds" not in wire and b"Waiting up to" not in wire
                           for wire in chat.wire)
        finally:
            web.shutdown()
            worker.join()


def fetch(name, **kwargs):
    return "web_fetch", {"url": URL + name, **kwargs}


def step(reply):
    return reply, 2000, 8, 2, "stop"


def records(names):
    return "".join("\n" + json.dumps({"description": "Description & details", "title": "The " + name,
                                      "url": URL + name}, separators=(",", ":")) for name in names)


def check_session(home, web, chat):
    config = home / ".keebcode/config"
    config.mkdir(parents=True)
    settings = config / "settings.toml"

    def configure(search, pages, enabled=("write", "web_search", "web_fetch")):
        def fields(headers):
            return "".join(f'{json.dumps(name)} = {json.dumps(value)}\n' for name, value in headers)
        settings.write_text(
            f'[tools]\nenabled = {json.dumps(enabled)}\nmax_result_bytes = 2048\n'
            '[web-search-headers]\n' + fields(search) + '[web-fetch-headers]\n' + fields(pages) +
            '[prompts]\ncompaction = "fixture summary"\n')

    configure(DEFAULT_HEADERS, DEFAULT_HEADERS)
    (config / "models.toml").write_text(
        f'[general]\nmodel = "test"\n[test]\nendpoint = "http://127.0.0.1:{chat.server_port}/v1"\n'
        'model = "fixture"\ncontext = 32768\nmax_tokens = 128\napi_key = "private-test-key"\n')

    tools = [
        {"type": "function", "function": {"name": "web_search",
            "description": "Search DuckDuckGo (Bing if blocked) for up to 10 URLs with short descriptions.",
            "parameters": {"type": "object", "required": ["query"],
                           "properties": {"query": {"type": "string"}}}}},
        {"type": "function", "function": {"name": "web_fetch",
            "description": "GET a web_search URL as readable text. Set raw=true for the original UTF-8 body. For PARTIAL keep the same raw setting and pass next_byte_offset as byte_offset.",
            "parameters": {"type": "object", "required": ["url"],
                           "properties": {"url": {"type": "string"}, "byte_offset": {"type": "integer"},
                                          "raw": {"type": "boolean"}}}}},
    ]

    def send(text, marker):
        os.write(fd, text.encode() + b"\r")
        return wait(marker)

    chat.script = list(map(step, [
        [("web_search", QUERY)], [fetch("11"), fetch("page", raw=True)],
        [fetch("10"), fetch("page", raw=True, byte_offset=2017)],
        [fetch("redirect"), fetch("blocked"), fetch("binary"), fetch("page", raw=True, byte_offset=2018),
         fetch("page", raw=True, byte_offset=9999)],
        "Web complete.",
    ]))
    with terminal(str(home), 140) as (fd, child, wait, startup):
        assert b"Execute + Web" in startup
        assert b"Tools Loaded - [write], [web_search], [web_fetch]" in startup
        send("/reload", b"Reloaded configuration")
        os.write(fd, b"\033[Z")
        wait(b"Plan mode")
        assert not web.requests and not chat.requests
        send("Check DuckDuckGo", b"Web complete.")
        assert chat.requests[0] == {"model": "fixture", "stream": True, "max_tokens": 128, "tools": tools,
                                    "messages": [{"role": "user", "content": "Check DuckDuckGo"}]}
        assert all(req["tools"] == tools for req in chat.requests)
        assert chat.requests[1]["messages"][1:] == [
            {"role": "assistant", "content": "", "reasoning_content": "checking",
             "tool_calls": [{"id": "call_0", "type": "function", "function": {
                 "name": "web_search", "arguments": json.dumps(QUERY)}}]},
            {"role": "tool", "tool_call_id": "call_0", "content": "OK results=10" + records(NAMES[:10])},
        ]
        results = [m["content"] for m in chat.requests[-1]["messages"] if m["role"] == "tool"]
        assert results[1].startswith("ERROR web_fetch Use an exact URL"), results
        assert results[2:] == ["PARTIAL next_byte_offset=2017\n" + PREFIX, "OK\nlast result",
                               "OK\n" + TAIL, "ERROR web_fetch HTTP 302", "ERROR web_fetch HTTP 429",
                               "ERROR web_fetch Binary response. Choose a UTF-8 text page.",
                               "ERROR web_fetch Invalid UTF-8. Use the previous next_byte_offset or another URL.",
                               "ERROR web_fetch Offset past end. Omit byte_offset to restart."], results
        paths = ("/page", "/10", "/page", "/redirect", "/blocked", "/binary", "/page", "/page")
        assert web.requests == [(DDG, PATH)] + [("docs.example", path) for path in paths]
        before_resume = len(web.requests)
        os.write(fd, b"/quit\r")
        assert child.wait(timeout=3) == 0

    # F2 keeps the original pair. The resumed turn must honor the edited list.
    configure(DEFAULT_HEADERS, DEFAULT_HEADERS, ["web_fetch"])
    with terminal(str(home), 3500, rows=36) as (fd, child, wait, _):
        send("/history", b"Project history")
        send("", b"Request 5/5")
        os.write(fd, b"\033[D" * 3 + b"\033OQ")
        wait(chat.wire[1])
        os.write(fd, b"\033[27ur")
        wait(b"Session resumed")
        assert len(chat.requests) == 5 and len(web.requests) == before_resume
        chat.script = [step("Ready to fetch.")]
        send("Continue", b"Ready to fetch.")
        assert chat.requests[-1]["tools"] == tools[1:]
        # A failed reload must retain the whole previous list, including its order.
        configure(SEARCH_HEADERS, FETCH_HEADERS)
        send("/reload", b"Reloaded configuration")
        web.search_headers, web.fetch_headers = SEARCH_HEADERS, FETCH_HEADERS
        configure([], [("User-Agent", "Bad/1.0"), ("X-Test", "bad\r\nX-Extra: invalid")])
        send("/reload", b"[web-fetch-headers] X-Test must be")
        os.write(fd, b"\001\177")
        configure(SEARCH_HEADERS, FETCH_HEADERS)
        chat.script = [step("Short summary."), step([fetch("page", raw=True, byte_offset=2017)]), step("Fetched again.")]
        send("/compact", b"A accept")
        assert "tools" not in chat.requests[-1]
        os.write(fd, b"a")
        wait(b"Compaction applied")
        os.write(fd, b"\033[Z")
        wait(b"Execute mode")
        send("Resume", b"Fetched again.")
        assert chat.requests[-1]["tools"][-2:] == tools
        assert chat.requests[-1]["messages"][-1]["content"] == "OK\n" + TAIL
        configure(SEARCH_HEADERS, [])
        send("/reload", b"Reloaded configuration")
        web.fetch_headers = []
        chat.script = [step([fetch("10")]), step("Headers cleared.")]
        send("Fetch again", b"Headers cleared.")
        assert chat.requests[-1]["messages"][-1]["content"] == "OK\nlast result"
        send("/web", b"Web tools disabled")
        chat.script = [step([("web_search", QUERY), fetch("page")]), step("Disabled.")]
        send("Check off", b"Disabled.")
        for req in chat.requests[-2:]:
            assert [t["function"]["name"] for t in req["tools"]] == ["write"]
        assert all("Tool unavailable" in m["content"] for m in chat.requests[-1]["messages"][-2:])
        assert len(web.requests) == before_resume + 2
        send("/web", b"Web tools enabled")
        chat.script = [step([fetch("hang")])]
        os.write(fd, b"cancel test\r")
        wait(b"TOOL  web_fetch")
        assert web.waiting.wait(3)
        assert chat.requests[-1]["tools"][-2:] == tools
        send("/web", b"Finish or cancel the current turn")
        os.write(fd, b"\001\177\033[27u")
        wait(b"Context retained")
        assert web.cancelled.wait(3)
        send("/web", b"Web tools disabled")
        send("/new", b"Sent 0")
        chat.script = [step("New chat."), step([fetch("page")]), step("Links cleared.")]
        send("New task", b"New chat.")
        assert chat.requests[-1]["tools"][-2:] == tools
        send("Old link", b"Links cleared.")
        assert "Use an exact URL" in chat.requests[-1]["messages"][-1]["content"]
        assert len(web.requests) == before_resume + 3
        os.write(fd, b"/quit\r")
        assert child.wait(timeout=3) == 0
    web.fetch_headers = FETCH_HEADERS
    check_enabled(home, web, chat, configure, tools)
    configure(SEARCH_HEADERS, FETCH_HEADERS)


def check_enabled(home, web, chat, configure, tools):
    def send(text, marker):
        os.write(fd, text.encode() + b"\r")
        return wait(marker)

    def reload_with(*names):
        configure(SEARCH_HEADERS, FETCH_HEADERS, names)
        send("/reload", b"Reloaded configuration")

    before = len(web.requests)
    configure(SEARCH_HEADERS, FETCH_HEADERS, ["web_search"])
    with terminal(str(home), 140) as (fd, child, wait, startup):
        assert b"Execute + Web" in startup and b"web_fetch" not in startup
        chat.script = [step([("web_search", QUERY)]), step([fetch("10")]), step("Search only.")]
        send("Try both", b"Search only.")
        assert all(req["tools"] == tools[:1] for req in chat.requests[-3:])
        assert "Tool unavailable" in chat.requests[-1]["messages"][-1]["content"]
        assert web.requests[before:] == [(DDG, PATH)]

        send("/web", b"Web tools disabled")
        reload_with("web_fetch")
        chat.script = [step("Still off.")]
        send("Check state", b"Still off.")
        assert "tools" not in chat.requests[-1]
        send("/web", b"Web tools enabled. Fetch opens links from results.")
        chat.script = [step([fetch("10"), ("web_search", QUERY)]), step("Fetch only.")]
        send("Open earlier result", b"Fetch only.")
        assert all(req["tools"] == tools[1:] for req in chat.requests[-2:])
        assert chat.requests[-1]["messages"][-2]["content"] == "OK\nlast result"
        assert "Tool unavailable" in chat.requests[-1]["messages"][-1]["content"]

        reload_with()
        send("/web", b"No web tools configured.")
        send("/new", b"Sent 0")
        chat.script = [step("No web."), step("Restored.")]
        send("Text only", b"No web.")
        assert chat.requests[-1] == {"model": "fixture", "stream": True, "max_tokens": 128,
                                     "messages": [{"role": "user", "content": "Text only"}]}
        reload_with("web_fetch", "web_search")
        send("Back on", b"Restored.")
        assert chat.requests[-1]["tools"] == tools[::-1]
        assert web.requests[before:] == [(DDG, PATH), ("docs.example", "/10")]
        os.write(fd, b"/quit\r")
        assert child.wait(timeout=3) == 0


def check_routes(home, web, chat):
    # Each process uses the default interval and starts its first search immediately.
    def search(query, encoded, expected, reason=None):
        with terminal(str(home), 150) as (fd, child, wait, _):
            def send(text, marker):
                os.write(fd, text.encode() + b"\r")
                return wait(marker)

            before = len(web.requests)
            chat.script = [step([("web_search", {"query": query})]), step("Search complete.")]
            started = time.monotonic()
            output = send("Search", b"Search complete.")
            assert b"Waiting up to" not in output
            destinations = [(DDG, "/html/?q=" + encoded)]
            if reason:
                destinations.append((BING, "/search?q=" + encoded + "&count=10"))
                assert f"DuckDuckGo returned {reason}. Trying Bing once.".encode() in output, output[-500:]
            assert web.requests[before:] == destinations, web.requests[before:]
            assert chat.requests[-1]["messages"][-1] == {
                "role": "tool", "tool_call_id": "call_0", "content": expected}
            assert b"Trying Bing" not in chat.wire[-1] and b"private server error" not in chat.wire[-1]
            if query.startswith("captcha "):
                chat.script = [step([fetch("backup")]), step("Fallback link opened.")]
                send("Fetch backup", b"Fallback link opened.")
                assert web.requests[-1] == ("docs.example", "/backup")
                assert chat.requests[-1]["messages"][-1]["content"] == "OK\nlast result"
            if query in ("short", "503", "both"):
                # Neither a fresh chat nor a failed search resets the clock.
                send("/new", b"Sent 0")
                send("/reload", b"Reloaded configuration")
                count = len(web.requests)
                chat.script = [step([("web_search", QUERY)])]
                output = send("Search again", b"before the next web search. Esc cancels.")
                delay = re.search(rb"Waiting up to (\d+)s", output)
                assert delay and 20 - (time.monotonic() - started) <= int(delay[1]) <= 20, output[-500:]
                os.write(fd, b"\033[27u")
                wait(b"Context retained")
                assert len(web.requests) == count
            os.write(fd, b"/quit\r")
            assert child.wait(timeout=3) == 0

    backup = "OK results=10" + records(FALLBACK[:10])
    search("captcha " + QUERY["query"], "captcha%20" + ENCODED, backup, "a CAPTCHA")
    search("short", "short", "OK results=1" + records(NAMES[:1]))
    search("403", "403", backup, "HTTP 403")
    search("429", "429", backup, "HTTP 429")
    search("both", "both", "ERROR web_search HTTP 429", "a CAPTCHA")
    search("empty", "empty", "OK results=0")
    search("unknown", "unknown", "ERROR web_search DuckDuckGo returned no recognizable results. Try a different query.")
    search("503", "503", "ERROR web_search HTTP 503")
    search("big", "big", "ERROR web_search DuckDuckGo response exceeds 2 MiB.")


def check_formats(home, web, chat):
    settings = home / ".keebcode/config/settings.toml"
    settings.write_text('[tools]\nenabled = ["web_search", "web_fetch"]\nmax_result_bytes = 2048\n'
                        '[web-fetch-headers]\nUser-Agent="KeebCode/0.1"\n')
    web.search_headers = []
    web.fetch_headers = DEFAULT_HEADERS
    web.raw_paths = set()
    before = len(web.requests)
    chat.script = list(map(step, [
        [("web_search", {"query": "formats"})],
        [fetch("6"), fetch("7", raw=False), fetch("8")],
        [fetch("6", byte_offset=2017), fetch("6", byte_offset=9999), fetch("9")],
        [fetch("page"), fetch("empty-page"), fetch("fragment"), fetch("6", raw="false")],
        [fetch("boundary"), fetch("invalid"), fetch("6", byte_offset=2018)],
        "Formats done.",
    ]))
    with terminal(str(home), 150) as (fd, child, wait, _):
        os.write(fd, b"Check formats\r")
        wait(b"Formats done.", timeout=6)
        results = [m["content"] for m in chat.requests[-1]["messages"] if m["role"] == "tool"]
        assert results[1:] == [
            "PARTIAL next_byte_offset=2017\n" + PARSED_PREFIX,
            "OK\n" + MARKDOWN, "OK\n<html><b>literal</b></html>",
            "OK\n" + PARSED_TAIL, "ERROR web_fetch Offset past end. Omit byte_offset to restart.",
            "ERROR web_fetch HTML exceeds 4 MiB. Try raw=true.",
            "OK\n" + "x" * 2009 + "🌐 raw & text",
            "ERROR web_fetch No readable HTML text. Try raw=true.", "OK\nOne & two",
            "ERROR web_fetch raw must be a boolean.",
            "OK\nExact bound",
            "ERROR web_fetch Invalid UTF-8. Use the previous next_byte_offset or another URL.",
            "ERROR web_fetch Invalid UTF-8. Use the previous next_byte_offset or another URL.",
        ], [(len(r), r[:65], r[-40:]) for r in results]
        assert len(web.requests) == before + 13, web.requests[before:]
        web.raw_paths = {"/9", "/empty-page"}
        chat.script = [step([fetch("9", raw=True), fetch("empty-page", raw=True)]), step("Raw retry done.")]
        os.write(fd, b"Retry as source\r")
        wait(b"Raw retry done.")
        results = [m["content"] for m in chat.requests[-1]["messages"] if m["role"] == "tool"]
        assert results[-2:] == ["PARTIAL next_byte_offset=2018\n" + "x" * 2018,
                                "OK\n<script>payload</script><nav>unrelated</nav>"]
        assert len(web.requests) == before + 15
        os.write(fd, b"/quit\r")
        assert child.wait(timeout=3) == 0


def check_interval(home, web, chat):
    settings = home / ".keebcode/config/settings.toml"
    original = settings.read_text()

    def configure(seconds):
        settings.write_text(original.replace("[tools]", f"[tools]\nweb_search_interval_seconds = {seconds}"))

    def send(text, marker):
        os.write(fd, text.encode() + b"\r")
        return wait(marker)

    batch = [("web_search", {"query": query}) for query in ("short", "empty")]
    configure(1)
    with terminal(str(home), 150) as (fd, child, wait, _):
        before = len(web.search_starts)
        chat.script = [step(batch), step("Timed pair done.")]
        output = send("Two searches", b"Timed pair done.")
        assert b"Waiting up to 1s" in output
        first, second = web.search_starts[before:]
        assert second - first >= 0.9, (first, second)

        # Extend from the last dispatch. A rejected edit keeps the working interval.
        configure(45)
        send("/reload", b"Reloaded configuration")
        configure(-1)
        send("/reload", b"web_search_interval_seconds must be nonnegative")
        os.write(fd, b"\001\177")
        chat.script = [step([("web_search", QUERY)])]
        output = send("Wait", b"before the next web search. Esc cancels.")
        delay = re.search(rb"Waiting up to (\d+)s", output)
        assert delay and 40 <= int(delay[1]) <= 45, output[-500:]
        os.write(fd, b"\033[27u")
        wait(b"Context retained")
        assert len(web.search_starts) == before + 2

        # A shorter interval applies immediately, including within the next batch.
        configure(0)
        send("/reload", b"Reloaded configuration")
        chat.script = [step(batch), step("Immediate pair done.")]
        output = send("No wait", b"Immediate pair done.")
        assert b"Waiting up to" not in output and len(web.search_starts) == before + 4
        os.write(fd, b"/quit\r")
        assert child.wait(timeout=3) == 0
