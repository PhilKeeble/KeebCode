#include "config/Settings.hpp"
#include "config/Toml.hpp"
#include "ui/Editor.hpp"
#include "ui/Mouse.hpp"
#include "ui/Selection.hpp"
#include "ui/Scrollbar.hpp"
#include "ui/Palette.hpp"
#include "ui/Transcript.hpp"
#include "ui/DiffView.hpp"
#include "tools/Tools.hpp"
#include "tools/Html.hpp"
#include "tools/Search.hpp"
#include "core/Skills.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include "ui/WindowsInput.hpp"
#include <clocale>
#include "core/Compaction.hpp"
#include "core/LoopDetector.hpp"
#include "core/MessageQueue.hpp"
#include "history/Project.hpp"
#include "net/Sse.hpp"
#include "tools/ShellOutput.hpp"
#include "providers/Chat.hpp"
#include "tools/Registry.hpp"
#include <algorithm>
#include <iostream>
#include "data/Json.hpp"
#include <stdexcept>
#include <sstream>

namespace {
using namespace keeb;


void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

template<class F>
void must_fail(F action) {
    try { action(); }
    catch (const std::exception&) { return; }
    throw std::runtime_error("Expected failure");
}

void workspace_search() {
    namespace fs = std::filesystem;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root = fs::temp_directory_path() / ("keebcode-search-" + std::to_string(stamp));
    check(fs::create_directory(root), "Create search fixture");
    struct Cleanup {
        fs::path path;
        ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); }
    } cleanup{root};
    auto write = [&](const char* name, const std::string& bytes) {
        std::ofstream file(root / name, std::ios::binary);
        file << bytes;
        check(file.good(), "Write search fixture");
    };
    // Split a Unicode match across the 8 KiB probe and keep both lines short.
    const std::string query = "\xe2\x98\x83";
    const auto content = std::string(8190, 'x') + "\n" + query + "\n" + query + "\n" + std::string(80000, 'y');
    write("a.hpp.in", content);
    write("b.wav", content);
    write("c.log", std::string(100000, '\0'));
    write("d.cpp", std::string(100000, '\xff'));
    Json args{{"query", query}, {"path", root.string()}};
    SearchProgress scan;
    auto progress = [&](SearchProgress update) { scan = update; };
    auto item = [&](const std::string& line) {
        return (root / "a.hpp.in").string() + ":" + line + "\n> " + line + " " + query + "\n";
    };
    const auto first = browse("search", args, 128 + item("2").size(), 0, {}, progress);
    check(first == "PARTIAL next_offset=1 skipped_files=1\n" + item("2"),
          "Search pages by matches and counts excluded files before reading");
    args["offset"] = 1;
    const auto last = browse("search", args, 4096, 0, {}, progress);
    check(last == "PARTIAL matches=2 skipped_files=3 (excluded type, binary, invalid UTF-8 or >16 MiB, use read for text)\n" +
                  item("3"), "Search continuation omits earlier matches");
    check(scan.files == 3 && scan.total == 3 && scan.bytes == content.size() + 2 * 8192,
          "Read only the probes of disguised binaries and no bytes of excluded types");
    for (bool during_scan : {false, true}) {
        std::stop_source cancel;
        auto interrupt = [&](SearchProgress update) {
            if ((update.total != 0) == during_scan) cancel.request_stop();
        };
        must_fail([&] { browse("search", args, 4096, 0, cancel.get_token(), interrupt); });
        check(cancel.stop_requested(), "Search cancellation during discovery and scanning");
    }
}

void web_tools() {
    ToolSettings configured;
    configured.enabled = {"web_search", "web_fetch"};
    const auto enabled = tools_for_mode(configured, Mode::Plan, true, true);
    check(enabled.enabled == std::vector<std::string>{"web_search", "web_fetch"}, "Web tools in Plan");
    check(tools_for_mode(configured, Mode::Execute, false, false).enabled.empty(), "Disabling Web removes both tools");
    check(tools_for_mode({}, Mode::Execute, false, true).enabled.empty(), "Web cannot add unlisted tools");
    configured.enabled = {"web_fetch", "read", "web_search", "write"};
    check(tools_for_mode(configured, Mode::Plan, false, true).enabled ==
          std::vector<std::string>{"web_fetch", "read", "web_search"}, "Plan keeps configured order");
    check(tools_for_mode(configured, Mode::Plan, false, false).enabled ==
          std::vector<std::string>{"read"}, "Plan and Web filters compose");
    must_fail([&] { arguments({}, "web_search", R"({"query":"x"})"); });
    must_fail([&] { arguments(enabled, "web_search", R"({"query":"x","offset":0})"); });
    must_fail([&] { arguments(enabled, "web_search", R"({"query":"x","web_search_interval_seconds":0})"); });
    must_fail([&] { arguments(enabled, "web_fetch", R"({"url":"x","byte_offset":1.5})"); });
    must_fail([&] { arguments(enabled, "web_fetch", R"({"url":"x","headers":{}})"); });
    check(arguments(enabled, "web_fetch", R"({"url":"x","raw":true})").at("raw").boolean(),
          "Fetch accepts a raw boolean");
    for (const auto* bad : {"1", "null", "\"false\"", "[]", "{}"})
        must_fail([&] { arguments(enabled, "web_fetch", std::string(R"({"url":"x","raw":)") + bad + "}"); });
    check(web::encoded_query("C++ #1 & é") == "C%2B%2B%20%231%20%26%20%C3%A9", "Query encoding");
    must_fail([] { web::encoded_query("  \t"); });
    must_fail([] { web::encoded_query(std::string(2049, 'q')); });
    for (const auto* bad : {"file:///etc/passwd", "http://a@b.org/", "http://localhost", "http://127.0.0.1/",
                            "http://[::1]/", "https://evil.example\\@example.org", "https://bad.example\r\n",
                            "http://test.LOCAL", "https://host.docker.internal/", "http:///no-host",
                            "https://-bad.example/", "http://bad..example/", "http://a.example:443"})
        check(!web::usable_url(bad), "Reject an unusable search destination");
    web::State state;
    std::stop_source cancel;
    std::string notice;
    auto search = [&](const std::string& query) {
        auto cancel_wait = [&](const std::string& message) {
            notice += message;
            cancel.request_stop();
        };
        web::search(state, Json{{"query", query}}, enabled, 512, cancel.get_token(), cancel_wait);
    };
    must_fail([&] { search("   "); });
    check(!state.last_search && notice.empty(), "Invalid queries do not reserve a search interval");
    const auto previous = std::chrono::steady_clock::now();
    state.last_search = previous;
    must_fail([&] { search("cancel in wait"); });
    check(state.last_search == previous && notice.starts_with("Waiting up to ") &&
          notice.find("Bing") == std::string::npos, "Cancelling a wait neither extends it nor starts Bing");
    notice.clear();
    must_fail([&] { search("already cancelled"); });
    check(state.last_search == previous && notice.empty(), "Cancelled search does not wait or fall back");
}

void readable_html() {
    using web::html::readable;
    check(web::html::looks_like_html("\xef\xbb\xbf  <!--generated-->\n<!DOCTYPE HTML>"), "Sniff HTML");
    check(!web::html::looks_like_html("if (x < y)"), "Ordinary text is not HTML");
    check(web::html::looks_like_html("<DIV class='doc'>") &&
          !web::html::looks_like_html("<htmlish>"), "Only sniff actual HTML tags");
    auto doc = R"html(<!doctype html><HTML><head><title>Skip</title>
        <STYLE>h1 { color: red }</STYLE></head><body>
        <nav>navigation</nav><div>other</div><MAIN role="main">
        <script>if (a < b) fake = '<h1>Injected</h1>';</script>
        <h1>Example<a class="headerlink">#</a></h1><!-- Removed -->
        <p data-label="a > b">std::<b>vector</b>&lt;T&gt; &amp; &#x1f310;</p>
        <div hidden>hidden</div><section aria-hidden="true">hidden</section>
        <aside>unrelated</aside><form>log in</form><template>ignored</template>
        <svg><path d="irrelevant"/></svg>
        <ul><li>One</li><li><a href="/path">Two</a></li></ul>
        <table><tr><th>Key</th><th>Value</th></tr>
          <tr><td>A</td><td><p>B &amp; C</p></td></tr></table>
        <pre><code><span>if</span> (x &lt; y) {
    run();
}</code></pre></MAIN><footer>copyright</footer></body></HTML>)html";
    check(readable(doc) == "# Example\n\nstd::vector<T> & 🌐\n\n- One\n- Two\n\nKey | Value\nA | B & C"
                           "\n\n```\nif (x < y) {\n    run();\n}\n```", "Readable HTML structure and code");
    check(readable("<p>Before</p><DIV ROLE=main><p>One<br>Two</p></div>After") == "One\nTwo",
          "Prefer case-insensitive main landmarks");
    check(readable("Outside<article>First</article><article>Second</article>Tail") == "First\n\nSecond",
          "Retain multiple articles");
    check(readable("<div id=content>Other topics<div id=main><h2>Syntax</h2>"
                   "<section id=site-user-feedback-footer>Rate this</section>"
                   "<table><tr><td>One</td><td></td><td>Three</td><td></td></tr>"
                   "<tr><td><pre>int x;</pre></td><td>Note</td></tr></table></div></div>") ==
          "## Syntax\n\nOne |  | Three\n```\nint x;\n```\nNote", "Keep code fences separate from table cells");
    check(readable("<html><head><title>Title</title></head><body>Read  <b>this</b> &lt;b&gt; "
                   "x < 3<!-- hidden --> <script>bad") == "Read this <b> x < 3", "Body and unclosed script");
    check(readable("<div id='content'><h2>Heading</h2><pre>   indented\n") ==
          "## Heading\n\n```\n   indented\n```", "Unclosed pre retains indent");
    check(readable("<script>not text</script><style>hidden</style>").empty(), "No page text");
    check(readable("<article><svg/><style/><a data-contenteditbtn>Edit</a><span hidden=\"\">noise</span>"
                   "<p>std::&lt;&amp;&#x3e;</p></article>") == "std::<&>", "Skip controls and decode once");
    check(readable("<div><div>Intro<script>let x='</scripted>fake';</SCRIPT><p>Text</p>") ==
          "Intro\n\nText", "A raw text end tag needs a matching name");
    std::string deep;
    for (int i = 0; i < 260; ++i) deep += "<div>";
    check(readable(deep + "too deep").empty(), "Nesting is bounded");
    std::stop_source cancelled;
    cancelled.request_stop();
    must_fail([&] { readable(doc, cancelled.get_token()); });
}

void duckduckgo_results() {
    std::string html = R"html(
        <a class="result__a" href="https://nav.example/">Navigation</a>
        <div class="result web-result result--ad">
          <a class="result__a" href="https://ad.example/">Ad</a></div>
        <div class="result"><a class="result__a" href="//duckduckgo.com/l/?xuddg=https://x.example">Bad key</a></div>
        <div class="result"><a class="result__a" href="//duckduckgo.com/l/?uddg=https://x.example/%G1">Bad escape</a></div>
        <div class="result"><a class="result__a" href="/l/?uddg=https%3A%2F%2Fx.example%2F%00">NUL</a></div>
        <div class="result"><a class="result__a" href="/l/?uddg=http%3A%2F%2Flocalhost%2F">Local</a></div>
        <div class="result"><a class="result__a" href="https://broken.example/">No close</div>
        <div class="result results_links results_links_deep web-result ">
          <div class="links_main links_deep result__body">
            <h2 class="result__title"><a rel="nofollow" class="result__a"
               href="//duckduckgo.com/l/?uddg=https%3A%2F%2Fexample.org%2Fa%2Bb%3Fx%3D%2526%26y%3D1&amp;rut=abc">A <b>B</b></a></h2>
            <div class="result__extras"><a class="result__url" href="https://other.example/">Ignore</a></div>
            <a class="result__snippet" href="//duckduckgo.com/l/"> A&nbsp;&amp; <b>&#66;</b> &#x1F310; &lt;T&gt; </a>
          </div></div>
        <div class="result"><a class="result__a" href="https://example.org/a+b?x=%26&amp;y=1">Duplicate</a>
          <a class="result__snippet">Discard this duplicate snippet</a></div>
        <div class='web-result'><a href='https://duckduckgo.com/l/?rut=abc&amp;uddg=https%3a%2f%2fexample.org%2f' class='result__a'>Missing snippet</a></div>
        <div class="result"><a data-href="https://ignored.example/" class="other result__a"
          href="http://example.org/?a=1&amp;b=2">CAPTCHA challenge-form</a>
          <a class="result__snippet">anomaly-modal__title</a></div>)html";
    for (int i = 1; i <= 12; ++i)
        html += "<div class=result><a class=result__a href='https://example.org/" + std::to_string(i) +
                "'>Hit</a><a class=result__snippet>Snippet</a></div>";
    const auto hits = web::duckduckgo_hits(html);
    check(hits && hits->size() == 10 && hits->front().url == "https://example.org/a+b?x=%26&y=1" &&
          hits->front().title == "A B" && hits->front().description == "A & B 🌐 <T>" &&
          hits->at(1).url == "https://example.org/" && hits->at(1).description.empty() &&
          hits->at(2).url == "http://example.org/?a=1&b=2" && hits->at(2).description == "anomaly-modal__title" &&
          hits->back().url == "https://example.org/7" && hits->back().description == "Snippet",
          "Ten distinct organic DuckDuckGo results with intact destinations and matched snippets");
    const auto empty = web::duckduckgo_hits("<div class='no-results'><h1>No results</h1></div>");
    check(empty && empty->empty(), "A no-match page is not a challenge");
    check(!web::duckduckgo_hits("<form action='/anomaly.js' id='challenge-form'></form>") &&
          !web::duckduckgo_hits("<div class=\"anomaly-modal__title\">Please verify</div>"),
          "Recognize DuckDuckGo challenge markup");
    must_fail([] { web::duckduckgo_hits("<html>CAPTCHA challenge-form anomaly-modal</html>"); });
    must_fail([] { web::duckduckgo_hits("<div class='result'><a class='result__a' href='https://x.example/'>"); });
    must_fail([] { web::duckduckgo_hits("<div class='no-results'>\x80</div>"); });
}

void bing_results() {
    std::string html = R"html(<li class="b_ad"><h2><a href="https://ad.example/">Ad</a></h2></li>
        <li class="b_algo"><h2><a href="javascript:void(0)">Bad</a></h2></li>
        <li class="b_algo"><h2><a href="/ck/a?u=a1!!!!">Broken</a></h2></li>
        <li class="b_algo" data-id><h2><a target="_blank" href="https://www.bing.com/ck/a?!&amp;u=a1aHR0cHM6Ly9leGFtcGxlLm9yZy8&amp;ntb=1">A <strong>B</strong></a></h2>
        <div class="b_caption"><p class="b_lineclamp2">A&nbsp;&amp; &#66; &#x1F310; &lt;T&gt;</p></div></li>
        <li class="b_algo"><h2><a href="https://example.org/">Duplicate</a></h2></li>
        <li class='b_algo other'><h2><a href='http://example.org/?a=1&amp;b=2'>Second</a></h2></li>)html";
    for (int i = 1; i <= 12; ++i)
        html += "<li class=b_algo><h2><a href='https://example.org/" + std::to_string(i) + "'>Hit</a></h2></li>";
    const auto hits = web::bing_hits(html);
    check(hits.size() == 10 && hits[0].url == "https://example.org/" && hits[0].title == "A B" &&
          hits[0].description == "A & B 🌐 <T>" && hits[1].url == "http://example.org/?a=1&b=2" &&
          hits[1].description.empty() && hits.back().url == "https://example.org/8",
          "Ten distinct Bing results with decoded URLs and text");
    check(web::bing_hits("<li class=\"b_no\">No results</li>").empty(), "Recognize no results");
    must_fail([] { web::bing_hits("<html>Please solve this challenge</html>"); });
    must_fail([] { web::bing_hits("<li class='b_algo'><h2><a href='https://x.example/'>"); });
}

void search_limits() {
    check(web::search_result({}, 512) == "OK results=0", "No fabricated results");
    std::vector<web::Hit> hits;
    for (int i = 0; i < 11; ++i)
        hits.push_back({"https://example.org/" + std::to_string(i), "Title", std::string(300, '"')});
    hits.front().description = std::string(236, 'a') + "🌐 extra";
    const auto clipped = web::search_result(hits, 16384);
    check(clipped.starts_with("OK results=10\n{\"description\":\"" + std::string(236, 'a') + "…\""),
          "Clip the description at a whole UTF-8 character with an ellipsis");
    web::Links links;
    const auto small = web::search_result(hits, 512);
    web::remember(links, small);
    check(small.size() <= 512 && links.size() > 1 && links.size() < 10 && links.contains(hits[0].url) &&
          small.starts_with("OK results=" + std::to_string(links.size()) + "\n"),
          "Return fewer complete hits under a small tool budget without a search continuation");
    for (auto& hit : hits) hit.title = std::string(400, 't');
    const auto bounded = web::search_result(hits, 16384);
    links.clear();
    web::remember(links, bounded);
    check(bounded.size() <= 8192 && links.size() == 10 && !links.contains(hits.back().url) &&
          bounded.starts_with("OK results=10\n") && bounded.find(hits.front().title) != std::string::npos,
          "Count JSON escapes, keep complete titles and return only the first ten URLs");
}

void shell_output() {
    const std::string input = "\033[2K\033[38;5;27m╎\033[0m \033[48:2::1:2:3mtext\033[m\t[1]\r\n";
    for (std::size_t split = 0; split <= input.size(); ++split) {
        ShellOutput filter;
        auto bytes = input;
        std::string result(filter.plain_text(bytes.data(), split));
        result += filter.plain_text(bytes.data() + split, bytes.size() - split);
        check(result == "╎ text\t[1]\r\n", "ANSI formatting split between pipe reads");
    }
    ShellOutput filter;
    std::string malformed = "before\033[31\nok\033[\033[0m🌍\\033[31m";
    check(filter.plain_text(malformed.data(), malformed.size()) == "before\nok🌍\\033[31m",
          "Recover after malformed ANSI and preserve literal escape notation");
}

void parsing() {
    auto sample = Json::parse(R"({"text":"\ud83c\udf0d\n\"\\","x":[true,1.5e-2,null]})");
    check(sample.at("text").string() == "🌍\n\"\\", "Unicode escapes");
    check(Json::parse(sample.dump()) == sample, "JSON round trip");
    for (const auto* bad : {"[", "[1,]", "1e", "{\"a\":1,\"a\":2}", "null false", "01",
                            "\"\\ud800\"", "\"\xc0\x80\"", "\"\x80\"", "\"\\uZZZZ\""})
        must_fail([&] { Json::parse(bad); });
    must_fail([] { Json::parse(std::string(100, '[')); });

    std::istringstream input("[test]\r\nname = \"# label\" # comment\r\ncontext = 32_768\n"
                             "levels = [\"low\", \"high\"]\nprompt = \"\"\"\nline #1\n\"\"\"\n");
    auto table = parse_toml(input).at("test");
    check(table.keys() == std::vector<std::string>{"name", "context", "levels", "prompt"},
          "TOML keys retain their declaration order");
    check(table.at("name").string() == "# label" && table.at("context").integer() == 32768,
          "TOML comments and underscores");
    check(table.at("levels").array().size() == 2 && table.at("prompt").string() == "line #1\n",
          "TOML arrays and multiline text");
    for (const auto* bad : {"a=1", "[a]\nx=1\nx=2", "[a]\nx=1\n\"x\"=2", "[a]\nx=\"\"\"\n", "[a]\n[a]"}) {
        std::istringstream source(bad);
        must_fail([&] { parse_toml(source); });
    }
}

void editing() {
    check(next_key("\033OQx", false) == "\033OQ", "F2 key");
    check(next_key("\033[<64;2;", false).empty(), "Wait for wheel coordinates");
    check(mouse_event(next_key("\033[<64;2;3M!", false)).value().action == Mouse::WheelUp, "Wheel up");
    check(mouse_event("\033[<65;2;3M").value().action == Mouse::WheelDown, "Wheel down");
    check(mouse_event("\033[<0;2;3M").value().action == Mouse::Press, "Left press");
    check(!mouse_event("\033[<0;0;3M") && !mouse_event("\033[<0;1;999999999999M"), "Invalid mouse coordinates");
    const auto motion = mouse_event("\033[<32;5;10M").value();
    check(motion.action == Mouse::Drag && motion.column == 4 && motion.row == 9, "Drag coordinates");
    check(mouse_event("\033[<0;1;3m").value().action == Mouse::Release, "Left release");
    check(mouse_event("\033[<2;2;3M").value().action == Mouse::Right, "Right press");
    check(next_key("\033[M!", false).empty(), "Wait for complete classic mouse report");
    check(next_key("\033[Mabcx", false).size() == 6, "Do not type mouse coordinates");
    check(next_key("\033[13;", false).empty(), "Await split Shift+Enter");
    check(next_key("\033[13;2uA", false) == "\033[13;2u", "Modified Enter");
    check(next_key("\033[200~hello", false) == "\033[200~", "Bracketed paste");
    check(next_key("\033", false).empty() && next_key("\033", true) == "\033", "Escape timeout");
    check(next_key("\xe4\xb8", false).empty(), "Incomplete UTF-8");
    Editor editor;
    editor.insert("a界b");
    editor.left();
    editor.backspace();
    check(editor.draft == "ab" && editor.cursor == 1, "Multibyte backspace");
    editor.insert("🌍");
    editor.left();
    editor.erase();
    check(editor.draft == "ab" && editor.cursor == 1, "Multibyte delete");
}

void select_all() {
    Editor editor;
    editor.insert("one\n界\nthree\nfour");
    editor.left();
    editor.select_all();
    check(editor.selected() && !editor.retained_size(), "Select complete draft");
    editor.backspace();
    check(editor.draft.empty() && editor.cursor == 0 && !editor.selected(), "Clear selected draft");
    editor.insert("abc");
    editor.select_all();
    editor.insert("xyz");
    check(editor.draft == "xyz" && editor.cursor == 3, "Replace selected prompt");
    editor.select_all();
    editor.left();
    check(editor.cursor == 0 && !editor.selected(), "Collapse selection to start");
    editor.select_all();
    editor.erase();
    check(editor.draft.empty() && !editor.selected(), "Delete selection");
}

void windows_keys() {
    WindowsInput input;
    std::string out;
    const std::string keys = "\033[13;28;13;1;48;1_\033[13;28;13;0;48;1_"
                             "\033[9;15;9;1;16;1_\033[9;15;9;1;0;1_"
                             "\033[65;30;1;1;8;1_\033[46;83;0;1;256;1_"
                             "\033[0;0;55356;1;0;1_\033[0;0;57101;1;0;1_"
                             "\033[38;72;0;1;256;2_\033[13;28;13;1;32;1_";
    for (const auto& byte : keys) input.append(std::string_view(&byte, 1), out);
    check(out == "\033[13;2u\033[Z\t\001\033[3~🌍\033[A\033[A\r", "Split Windows key records");
    check(!input.pending(), "Complete Windows packets consumed");
}

void vertical_editing() {
    Editor editor;
    editor.insert("abcdef\nx\n\n12345");
    editor.vertical(-1, 20);
    check(editor.cursor == 9, "Reach empty line");
    editor.vertical(-1, 20);
    check(editor.cursor == 8, "Clamp on short line");
    editor.vertical(-1, 20);
    editor.vertical(-1, 20);
    check(editor.cursor == 5, "Restore column and stop at top");
    editor.left();
    for (int i = 0; i < 4; ++i) editor.vertical(1, 20);
    check(editor.cursor == editor.draft.size() - 1, "Horizontal movement resets goal, stop at bottom");
    editor.insert("!");
    editor.vertical(-1, 20);
    editor.vertical(-1, 20);
    editor.vertical(-1, 20);
    check(editor.cursor == 5, "Insertion resets goal");

    editor = {};
    editor.insert("abcd界xy\n\t\n12");
    editor.vertical(-1, 4);
    check(editor.cursor == editor.draft.find('\t'), "Avoid splitting a tab");
    editor.vertical(-1, 4);
    check(editor.cursor == editor.draft.find('x'), "Wide characters count in cells");
    editor.vertical(-1, 4);
    check(editor.cursor == 2, "Move across a soft wrap");
    editor = {};
    editor.insert("abcd");
    check(editor.vertical(-1, 4) && editor.cursor == 0, "Move up from an exact-width end");
    check(!editor.vertical(-1, 4), "Only report the top after reaching it");
    check(editor.vertical(1, 4) && editor.cursor == 4, "Return to the end of a wrapped line");
    check(!editor.vertical(1, 4), "Down at the last visual row");
}

void queued_messages() {
    MessageQueue queue;
    const std::string large(1024 * 1024 - 3, 'x');
    queue.append(large);
    queue.append("y");
    must_fail([&] { queue.append("z"); });
    must_fail([&] { queue.replace(1, "yy"); });
    check(queue.joined() == large + "\n\ny", "Failed queue edits preserve the entire queue");
    queue.replace(0, "first\nline");
    queue.append("last");
    queue.replace(1, "");
    check(queue.joined() == "first\nline\n\nlast", "Removal drops exactly one separator");
    must_fail([&] { queue.replace(0, " \t!local"); });
    must_fail([&] { queue.replace(0, "/new"); });
    must_fail([&] { queue.replace(2, "bad index"); });
    queue.replace(0, "");
    queue.replace(0, "");
    check(queue.empty(), "Removing the final message clears the queue");
    queue.append(std::string(1024 * 1024, 'a'));
    auto preview = wrap(queue.items().front(), 20, std::string::npos, 2);
    check(preview.clipped && preview.rows.size() == 2 && preview.columns == 20, "Bounded queue preview");
    preview = wrap("abc\n界ab\nlast", 4, std::string::npos, 2);
    check(preview.clipped && preview.rows.size() == 2 && preview.rows.back().text == "界ab",
          "Multiline preview counts wide characters and hard breaks");
}

void profile_budget(const Profile& profile, const Compaction& c) {
    const auto threshold = (std::int64_t{profile.context} * c.trigger + 99) / 100;
    check(!compaction_due(threshold - 1, c, profile) && compaction_due(threshold, c, profile),
          "Threshold independent of output reserve");
    const auto recent = threshold * c.recent_percent / 100;
    const std::vector<Turn> turns{{"task", "older", threshold - recent},
                                  {"latest", "recent", recent}};
    auto plan = plan_compaction({turns, {}}, threshold, c, profile);
    check(plan.prefix == 1 && plan.retained == recent + message_tokens("task"),
          "Keep the whole turn at the percentage boundary");
}

void configuration(const char* directory) {
    const auto settings = load_settings(directory);
    check(settings.tools.web_search_headers.empty() && settings.tools.web_fetch_headers.empty(),
          "No configured web headers when the tables are absent");
    check(settings.tools.web_search_interval_seconds == 20, "Default web search interval");
    check(settings.current().endpoint == "https://router.example/v1" &&
          settings.current().api_key == "test-key", "Hosted profile settings");
    const auto wire = model_request(settings.current(), "POST", "/chat/completions", "{}");
    check(wire.url == "https://router.example/v1/chat/completions" &&
          wire.headers == http::Headers{{"Authorization", "Bearer test-key"},
                                        {"Content-Type", "application/json"}},
          "Hosted request headers");
    auto tool_names = [&](Mode mode) {
        const auto active = tools_for_mode(settings.tools, mode, false, true);
        const auto request = Json::parse(request_body(settings.current(), {}, "Hello", &active));
        std::vector<std::string> names;
        for (const auto& item : request.at("tools").array())
            names.push_back(item.at("function").at("name").string());
        return names;
    };
    check(tool_names(Mode::Execute) == std::vector<std::string>{
              "read", "read_skill", "write", "edit", "search", "find", "shell", "list", "ask_user",
              "web_search", "web_fetch"},
          "Default Execute tools");
    check(tool_names(Mode::Plan) == std::vector<std::string>{
              "read", "read_skill", "search", "find", "list", "ask_user", "web_search", "web_fetch"},
          "Default Plan tools");
    const auto with_zword = tools_for_mode(settings.tools, Mode::Execute, true, true);
    check(with_zword.enabled == std::vector<std::string>{
              "read", "read_skill", "write", "edit", "search", "find", "list", "ask_user", "web_search", "web_fetch"},
          "Zword removes model shell only");
    const auto without_web = tools_for_mode(settings.tools, Mode::Plan, false, false);
    const auto schema = definitions(without_web).back();
    check(schema == Json{{"type", "function"}, {"function", Json{
        {"name", "ask_user"},
        {"description", "Ask the user one clarifying question and pause until they answer. Use when an answer is needed to continue."},
        {"parameters", Json{{"type", "object"}, {"properties", Json{{"question", Json{{"type", "string"}}}}},
                             {"required", Json::Array{"question"}}}}
    }}}, "Approved question schema");
    const auto& c = settings.compaction;
    const auto& profile = settings.current();
    const auto request = Json::parse(request_body(profile, {}, "Hello"));
    check(request.at("model").string() == profile.model, "Configured server model ID");
    if (profile.max_tokens)
        check(request.at("max_tokens").integer() == profile.max_tokens, "Configured output cap");
    else check(!request.contains("max_tokens"), "Leave output cap to the server");
    if (!profile.thinking.empty()) {
        const bool nested = profile.thinking_format == "chat_template_kwargs";
        const auto& options = nested ? request.at("chat_template_kwargs") : request;
        check(options.at("reasoning_effort").string() == profile.thinking &&
              !request.contains(nested ? "reasoning_effort" : "chat_template_kwargs"),
              "Configured thinking level and location");
    }
    for (const auto& [key, value] : profile.sampling)
        check(request.at(key).number() == value, "Configured sampler");
    for (const auto& [id, model] : settings.profiles) profile_budget(model, c);
    const auto& nemochonk = settings.profiles.at("nemochonk");
    check(nemochonk.context == 1048576 && nemochonk.levels == std::vector<std::string>{"low", "high", "max"},
          "NemoChonk window and template efforts");
    check(Json::parse(request_body(nemochonk, {}, "Hello")) == Json::parse(R"({
        "model":"mistral-nemochonk","stream":true,
        "stream_options":{"include_usage":true},
        "preserve_thinking":true,"reasoning_effort":"max",
        "temperature":1.0,"top_p":1.0,"min_p":0.005,
        "messages":[{"role":"user","content":"Hello"}]
    })"), "NemoChonk exact request options");
    const auto with_tools = Json::parse(request_body(nemochonk, {}, "Hello", &settings.tools));
    check(with_tools.at("preserve_thinking") == true && with_tools.at("reasoning_effort") == "max" &&
          with_tools.at("tools").array().size() == settings.tools.enabled.size() && !with_tools.contains("tool_choice") &&
          !with_tools.contains("response_format"), "NemoChonk ordinary tool request");
    for (const auto& tool : with_tools.at("tools").array())
        check(!tool.at("function").contains("strict"), "Do not claim strict tool arguments");
    check(c.preview_auto && c.trigger == 95 && c.recent_percent == 30 && c.automatic,
          "Automatic compaction configuration");
    check(c.prompt == "Test handoff.", "Configured compaction request");
}

void exact_requests() {
    Profile profile;
    profile.model = "local";
    Session session;
    auto request = [&] { return Json::parse(request_body(profile, session.history(), "Hi\n世界")); };
    check(request() == Json::parse(R"({"model":"local","stream":true,"messages":[
        {"role":"user","content":"Hi\n世界"}]})"), "First request must be minimal");

    session.begin("First task");
    session.append(Kind::Thinking, "Private stream");
    session.append(Kind::Answer, "A");
    session.append(Kind::Answer, "B");
    session.finish(true);
    session.begin("Cancelled");
    session.append(Kind::Answer, "partial");
    session.finish(false);
    session.notice("Local notice");
    check(session.transcript().size() == 6, "Lost visible events");
    check(request().at("messages") == Json::parse(R"([
        {"role":"user","content":"First task"},
        {"role":"assistant","content":"AB","reasoning_content":"Private stream"},
        {"role":"user","content":"Cancelled"},
        {"role":"user","content":"Hi\n世界"}])"), "Unexpected replay content");

    profile.thinking = "xhigh";
    profile.thinking_format = "chat_template_kwargs";
    profile.max_tokens = 4096;
    profile.stream_usage = true;
    profile.sampling["top_k"] = 20;
    auto body = request();
    check(body.at("stream_options").at("include_usage") == true, "Opt-in usage reporting");
    check(body.at("chat_template_kwargs").at("reasoning_effort") == "xhigh", "Template effort");
    check(body.at("top_k").integer() == 20 && body.at("max_tokens") == 4096, "Parameters");
    profile.thinking_format = "reasoning_effort";
    check(request().at("reasoning_effort") == "xhigh", "Top-level effort");
}

void streaming() {
    const std::string wire =
        ": keepalive\r\n\r\n"
        "data: {\"choices\":[{\"delta\":{\"reasoning_content\":\"one\"}}]}\r\n\r\n"
        "data: {\"choices\":[{\"delta\":{\"reasoning\":\" two\"}}]}\n\n"
        "data: {\"choices\":[{\"delta\":{\"content\":\"✓\"},\"finish_reason\":\"stop\"}]}\n\n"
        "data: {\"choices\":[],\n"
        "data: \"usage\":{\"prompt_tokens\":42,\"completion_tokens\":6,"
        "\"completion_tokens_details\":{\"reasoning_tokens\":4}}}\n\n"
        "data: [DONE]";
    for (std::size_t split = 0; split <= wire.size(); ++split) {
        std::string thoughts, answer;
        Decoder decoder([&](Kind kind, const std::string& text) {
            (kind == Kind::Thinking ? thoughts : answer) += text;
        });
        Sse parser([&](std::string_view data) { decoder.accept(data); });
        auto view = std::string_view(wire);
        parser.feed(view.substr(0, split));
        parser.feed(view.substr(split));
        parser.finish();
        decoder.finish();
        auto usage = decoder.usage();
        check(thoughts == "one two" && answer == "✓", "Corrupt split SSE event");
        check(usage.prompt == 42 && usage.completion == 6 && usage.reasoning == 4, "Missing usage");
    }
    std::string reasoning, answer;
    Decoder inline_thinking([&](Kind kind, const std::string& text) {
        (kind == Kind::Thinking ? reasoning : answer) += text;
    });
    for (auto piece : {"<thi", "nk>working</th", "ink>finished"}) {
        Json delta{{"content", piece}};
        Json event{{"choices", Json::Array{Json{{"delta", delta}}}}};
        inline_thinking.accept(event.dump());
    }
    inline_thinking.accept("[DONE]");
    inline_thinking.finish();
    check(reasoning == "working" && answer == "finished", "Split inline thinking");
    Decoder broken([](Kind, const std::string&) {});
    must_fail([&] { broken.accept("{"); });
    must_fail([&] { broken.accept(R"({"error":{"message":"invalid"}})"); });
    broken.accept(R"({"choices":[{"delta":{"content":"incomplete"}}]})");
    must_fail([&] { broken.finish(); });
    broken.accept(R"({"choices":[{"finish_reason":"length"}]})");
    must_fail([&] { broken.finish(); });
}

void selection() {
    const Rows rows{{"A界e\u0301"}, {"wrapped", "", true}, {"another"}, {"row"}};
    Selection range;
    range.press({2, 1});
    range.extend({0, 2});
    range.release();
    range.extend({3, 2});
    check(range.text(rows) == "界e\u0301wrapped\nan", "Reverse drag joins wraps and preserves Unicode");
    check(range.render(rows[3], 3) == "row", "Unselected row");
    range.press({0, 3});
    range.extend({0, 4});
    check(range.text(rows) == "e\u0301", "Combining mark stays with its letter");
    range.clear();
    check(range.text(rows).empty(), "Cleared selection");
}

void scrollbar() {
    check(!Scrollbar{10, 0, 0}.enabled(), "No scrollbar for a short transcript");
    for (int height : {2, 16, 100}) {
        for (int last : {1, 15, 1200, 10000000}) {
            Scrollbar bar{height, last, 0};
            check(bar.length() >= 1 && bar.length() < height && bar.thumb(0), "Thumb starts at top");
            bar.top = last;
            check(bar.thumb(height - 1) && !bar.thumb(height), "Thumb ends at bottom");
            const int grab = bar.length() - 1;
            check(bar.target(grab, grab) == 0 && bar.target(height - 1, grab) == last,
                  "Dragging a tall thumb keeps the grab offset");
            check(bar.target(-1, grab) == 0 && bar.target(height, grab) == last,
                  "Drag clamps to track");
        }
    }
}

void streamed_layout() {
    const std::string text = "a\n\nabcde界\t1234567890123456789🌍\n"
                             "ab\tcde\u0301 \r\ntext\n\n\nlast\n";
    for (int width : {5, 8, 16}) {
        Transcript live;
        std::vector<Entry> entries;
        for (auto kind : {Kind::Thinking, Kind::Answer, Kind::Output}) {
            entries.push_back({kind, {}});
            for (char byte : text) {
                entries.back().text += byte;
                live.update(entries, width);
                live.update(entries, width); // A wheel event without a stream delta
                Transcript fresh;
                fresh.update(entries, width);
                check(std::ranges::equal(live.rows(), fresh.rows(), [](const auto& a, const auto& b) {
                    return a.text == b.text && std::string_view(a.style) == b.style && a.band == b.band &&
                           a.continued == b.continued;
                }), "Cached stream agrees with fresh layout at every byte boundary");
            }
        }
    }
}

void tool_blocks() {
    const std::string prefix(255, 'x');
    const auto command = prefix + "🌍\ntail";
    Session shell;
    const auto status = shell.show_call({"c", "shell", Json{{"command", command}}.dump(), {}});
    check(status.preview == prefix && shell.transcript().back().text == "TOOL  shell  " + command,
          "Keep the full command for approval and cut only the status at a UTF-8 boundary");

    using namespace palette;
    ToolPreview previews[2];
    previews[0].append("wr", "{\"content\":\"first\\");
    previews[1].append("shell", "{\"command\":\"ls");
    previews[0].append("ite", "nsecond\\t\\\"test\\\"");
    Transcript preparing;
    preparing.update({}, 80, previews);
    const auto& draft = preparing.rows();
    check(draft.size() == 5 && draft[0].text.starts_with("Preparing  write") &&
          draft[1].text.ends_with("first") && draft[2].text == "second    \"test\"" &&
          draft[3].text.starts_with("Preparing  shell"), "Split escapes and independent tool previews");
    for (int i = 0; i < 35; ++i) {
        previews[i % 2].append("", i % 3 ? "ab\tcde界" : "\\n");
        preparing.update({}, 80, previews);
        Transcript fresh;
        fresh.update({}, 80, previews);
        check(std::ranges::equal(preparing.rows(), fresh.rows(), [](const auto& a, const auto& b) {
            return a.text == b.text && a.continued == b.continued && a.band == b.band;
        }), "Growing interleaved preview layout");
    }
    preparing.update({}, 80);
    check(draft.empty(), "No stale preview after cancellation");
    Transcript live;
    std::vector<Entry> entries{{Kind::Action, "TOOL"}, {Kind::Output, "first\n\n" + std::string(40, 'x')}};
    auto update = [&] { live.update(entries, 40); };
    update();
    entries.back().text += "6\n";
    update();
    const auto& rows = live.rows();
    check(rows.size() == 5 && std::string_view(rows[0].style) == running.heading, "Tool output is contiguous");
    for (int i = 1; i < 5; ++i)
        check(std::string_view(rows[i].style) == running.body, "Color wrapped and empty output lines");
    Selection selected;
    selected.press({1, 0});
    selected.extend({4, 0});
    check(selected.text(rows) == "first\n\n" + std::string(40, 'x') + "6", "Copy wrapped output without padding");

    entries.push_back({Kind::Diff, diff("demo", "old\nsame\n", "new\nsame\n")});
    update();
    entries.push_back({Kind::Failure, "error"});
    update();
    check(std::string_view(rows[0].style) == failure.heading && std::string_view(rows[1].style) == failure.body &&
          std::string_view(rows[5].style) == file && std::string_view(rows[6].style) == removed &&
          std::string_view(rows[7].style) == added && std::string_view(rows[8].style) == context &&
          std::string_view(rows[9].style) == failure.heading,
          "Recolor cached output without overwriting diff colors");
    check(rows[5].text == "Edited file  demo  +1 -1" && rows[8].number == 2 &&
          diff_gutter(rows[6]) == "  1 - " && diff_gutter(rows[7]) == "  1 + ", "Numbered change rows");
    entries.push_back({Kind::Action, "read"});
    entries.push_back({Kind::Output, "data"});
    entries.push_back({Kind::Success, "OK"});
    entries.push_back({Kind::Answer, "done"});
    update();
    check(rows[10].band == Band::None && std::string_view(rows[11].style) == success.heading &&
          std::string_view(rows[12].style) == success.body && std::string_view(rows[13].style) == success.heading &&
          rows[14].band == Band::None && rows[15].band == Band::None,
          "Separate tool calls and return to the normal transcript");
    Transcript replay;
    replay.update(entries, 40);
    check(std::ranges::equal(replay.rows(), rows, [](const auto& a, const auto& b) {
        return a.text == b.text && std::string_view(a.style) == b.style && a.band == b.band;
    }), "Incremental and history rendering agree");
}

void file_changes() {
    Rows rows;
    append_diff(rows, diff("a+b", "", "++ new\n-- old\n", true), 40);
    check(rows.size() == 3 && rows[0].text == "Created file  a+b  +2 -0" &&
          rows[2].number == 2 && rows[2].sign == '+', "Source lines resembling file headers");
    append_diff(rows, diff("old", "gone\n", "", false, true), 40);
    check(rows[3].text == "Deleted file  old  +0 -1" && rows[4].number == 1, "Deletion totals");
    append_diff(rows, diff("blob", "a", std::string("a\0b", 3)), 40);
    check(rows[5].text == "Edited file  blob" && rows[6].text.starts_with("Binary change"),
          "Binary changes have no invented counts");
    rows.clear();
    append_diff(rows, diff("name", "", "0123456789abcdef\n", true), 16);
    const auto n = static_cast<int>(rows.size());
    check(rows.back().continued && diff_gutter(rows.back()) == "      ", "Align wrapped changes");
    Selection selected;
    selected.press({n-2, 0});
    selected.extend({n-1, 5});
    check(selected.text(rows) == "0123456789abcdef", "Line numbers and signs stay out of clipboard");
    rows.clear();
    append_diff(rows, "--- a/x\n+++ b/x\n@@ -3,1 +3,2 @@\n+one\n two\n@@ -30,1 +31,0 @@\n-last\n", 40);
    check(rows.front().text == "Edited file  x  +1 -1" && rows[2].number == 4 &&
          rows.back().number == 30, "Resume numbering at each hunk");
}

void accounting() {
    Tokens tokens;
    tokens.begin(9);
    tokens.append(Kind::Thinking, "thought");
    tokens.append(Kind::Answer, "First reply");
    check(tokens.current().sent.estimated, "Streaming counts must be marked");
    tokens.finish({80, 20, 15}, History{});
    auto first = tokens.current();
    check(first.context.tokens == 100 && !first.context.estimated, "Count replayed reasoning");
    tokens.begin(94);
    tokens.append(Kind::Thinking, "more");
    tokens.append(Kind::Answer, "OK");
    tokens.finish({100, 8}, History{});
    auto totals = tokens.current();
    check(totals.sent.tokens == 180 && totals.received.tokens == 28, "Cumulative traffic");
    check(totals.context.estimated && totals.context.tokens == 102, "Estimate replayed reasoning");
    tokens.begin(111);
    tokens.finish({});
    check(tokens.current().sent.tokens == 180, "Connection error has no billable usage");
    tokens.begin(112);
    tokens.finish({110, 42});
    check(tokens.current().received.tokens == 70 && tokens.current().context.tokens == 102,
          "Truncated result counts toward traffic only");
    const std::vector<Turn> turns{{"one", "First reply"}, {"two", "OK"}};
    tokens.recount({turns, {}});
    check(tokens.current().sent.tokens == 290 && tokens.current().context.estimated,
          "Profile switch preserves session totals");
    tokens.begin(36, true);
    const auto context = history_tokens({turns, {}});
    tokens.append(Kind::Answer, "summary");
    check(tokens.current().context.tokens == context, "Summary must not replace active context");
    tokens.finish({36, 3});
    check(tokens.current().context.tokens == context && tokens.current().sent.tokens == 326,
          "Charge summary traffic only");
    tokens.begin(34);
    tokens.append(Kind::Answer, "response");
    tokens.finish({}, History{});
    check(tokens.current().sent.estimated && tokens.current().received.estimated, "Estimated totals");
    Tokens inconsistent;
    inconsistent.begin(50);
    inconsistent.append(Kind::Thinking, "abcdefgh");
    inconsistent.append(Kind::Answer, "x");
    inconsistent.finish({50, 1, 0}, History{});
    check(inconsistent.current().context.tokens == 53 && inconsistent.current().context.estimated,
          "Estimate exposed reasoning omitted from server reasoning usage");
}

void tool_accounting() {
    Tokens tokens;
    tokens.begin(1408);
    tokens.finish({1408, 4, 3}, History{});
    const std::vector<Call> calls{{"id", "read", "{}", ""}};
    tokens.begin(1500);
    tokens.append(Kind::Thinking, "thinking");
    tokens.tool_fragment(8);
    const auto streaming = tokens.current();
    check(tokens.preparing_tool() && streaming.context.tokens == 1504 &&
          streaming.received.tokens == 8, "Count partial arguments and replayed thinking");
    tokens.finish_calls({1500, 100, 90}, calls);
    const auto pending = tokens.current();
    check(!tokens.preparing_tool() && pending.context.estimated && pending.context.tokens > 1500 &&
          pending.sent.tokens == 2908 && pending.received.tokens == 104, "Carry the pending tool request");
    tokens.tool_result("result");
    const auto prompt = tokens.current().context.tokens;
    check(prompt == pending.context.tokens + message_tokens("result"), "Count each tool result once");
    tokens.begin(prompt);
    check(tokens.current().context.tokens == prompt, "Stable tool to continuation transition");
    const std::vector<Turn> turns{{"first", "answer", 1409}};
    const auto delta = tokens.finish({16049, 746, 1}, History{turns, {}});
    check(tokens.current().context.tokens == 16794 && delta == 16794 - 1409,
          "Use committed baseline for the complete turn");
    tokens.begin(17000);
    tokens.tool_fragment(4000);
    tokens.finish_calls({}, calls);
    check(tokens.current().received.tokens == 1850 && tokens.current().received.estimated,
          "Missing usage estimates tool bytes only once");
    tokens.abort_tools();
    check(tokens.current().context.tokens == 16794, "Restore committed context after cancellation");
}

void steering() {
    Session session;
    session.begin("original");
    session.steer("redirect");
    session.append(Kind::Answer, "done");
    session.finish(true);
    check(history_tokens(session.history()) == message_tokens("original")
          + message_tokens("redirect") + message_tokens("done"), "Count steering once");
    session.begin("recent");
    session.steer("correct");
    session.append(Kind::Answer, "updated");
    session.finish(true);
    Profile p;
    p.model = "fixture";
    auto body = [&](const std::string& prompt) {
        return Json::parse(request_body(p, session.history(), prompt)).at("messages");
    };
    check(body("summarize").array()[1].at("content").string() == "redirect",
          "Steering follows the original message");
    session.replace_prefix(1, 0, "summary");
    check(body("next") == Json::parse(R"([
        {"role":"user","content":"original"},{"role":"user","content":"redirect"},
        {"role":"assistant","content":"summary"},{"role":"user","content":"recent"},
        {"role":"user","content":"correct"},{"role":"assistant","content":"updated"},
        {"role":"user","content":"next"}])"), "All submitted steering survives compaction verbatim");
}

void compaction() {
    Session session;
    Profile p;
    p.context = 512;
    p.max_tokens = 32;
    Compaction c;
    c.trigger = 80;
    c.prompt = "test";
    c.recent_percent = 11;
    auto plan = [&] { return plan_compaction(session.history(), history_tokens(session.history()), c, p); };
    must_fail(plan);
    auto add = [&](std::string user, std::string answer) {
        session.begin(user);
        session.append(Kind::Answer, answer);
        session.finish(true);
    };
    add("task", std::string(600, 'a'));
    check(plan().prefix == 1, "One turn can be summarized below the threshold");
    add("old", "data");
    add("b", "B");
    add("c", "C");
    const auto first = plan();
    check(first.prefix == 2 && first.retained == 30, "Whole turns and older user messages");
    check(first.prompt == 178, "Summary budget");
    const auto blocked = plan_compaction(session.history(), first.before, c, p, 400);
    check(blocked.prompt == first.prompt && blocked.available == 80,
          "Hold space for an unsent draft without adding it to the summary");
    must_fail([&]{ plan_compaction(session.history(), first.before, c, p, 446); });
    const auto measured = plan_compaction(session.history(), 220, c, p);
    check(measured.before == 220 && measured.prompt == 209, "Account for provider template");
    check(!compaction_due(409, c, p) && compaction_due(410, c, p), "Trigger boundary");
    p.context = 400;
    const auto tight = plan();
    must_fail([&]{ check_summary(tight, std::string(640, 'x')); });
    p.context = 180;
    check(plan().prompt == 178, "Summary input fits without a fixed output cap");
    p.context = 178;
    must_fail(plan);
    p.context = 512;
    p.max_tokens = 480;
    must_fail(plan);
    p.max_tokens = 32;
    must_fail([&]{ check_summary(first, std::string(700, 'x')); });
    must_fail([&]{ check_summary(first, " \t\r\n"); });
    check(check_summary(first, "Progress: verified. Next: continue.") < first.before,
          "Accept a useful summary without fixed headings");
    const auto entries = session.transcript().size();
    session.replace_prefix(first.prefix, first.keep_rounds, "short");
    check(session.transcript().size() == entries && session.transcript()[1].text.size() == 600,
          "Compaction lost the original");
    c.recent_percent = 44;
    add("d", "D");
    check(plan().prefix == 2, "Include previous summary only with new eligible turns");
    session.replace_prefix(2, 0, "latest");
    check(Json::parse(request_body(p, session.history(), "more")).at("messages") == Json::parse(R"([
        {"role":"user","content":"task"},{"role":"user","content":"old"},
        {"role":"user","content":"b"},{"role":"assistant","content":"latest"},
        {"role":"user","content":"c"},{"role":"assistant","content":"C"},
        {"role":"user","content":"d"},{"role":"assistant","content":"D"},
        {"role":"user","content":"more"}])"), "Repeat compaction order");
}

void long_tool_compaction() {
    Session session;
    auto add_rounds = [&](int first, int last) {
        for (int i = first; i < last; ++i) {
            session.append(Kind::Thinking, "step_" + std::to_string(i));
            session.begin_round({{"call_" + std::to_string(i), "list", "{}", {}}});
            session.result(0, std::string(400, 'x'), true);
        }
        session.finish(false);
    };
    session.begin("task");
    add_rounds(0, 4);
    Compaction policy;
    policy.prompt = "handoff";
    Profile profile;
    profile.context = 2000;
    profile.max_tokens = 0;
    auto history = session.history();
    auto plan = plan_compaction(history, history_tokens(history), policy, profile);
    check(plan.prefix == 1 && plan.keep_rounds == 1,
          "Keep the newest complete tool exchange within a long first turn");
    auto older = summary_turns(history, plan.prefix, plan.keep_rounds);
    check(older.size() == 1 && older.front().rounds.size() == 3 &&
          older.front().rounds.back().calls.front().id == "call_2",
          "Exclude the recent tool exchange from the summary request");
    auto summary_body = Json::parse(request_body(profile, {older, {}}, "handoff"));
    check(summary_body.at("messages").array()[1].at("reasoning_content").string() == "step_0" &&
          summary_body.at("messages").array()[5].at("reasoning_content").string() == "step_2",
          "Summary sees older reasoning on assistant calls, not user messages");
    session.replace_prefix(plan.prefix, plan.keep_rounds, "summary");
    check(session.can_continue_from_tool(), "Compaction retains a completed tool result");
    auto body = Json::parse(request_body(profile, session.history(), ""));
    const auto& messages = body.at("messages").array();
    check(messages.size() == 4 && messages[0].at("content").string() == "task" &&
          messages[1].at("content").string() == "summary" &&
          messages[2].at("tool_calls").array().front().at("id").string() == "call_3" &&
          messages[2].at("reasoning_content").string() == "step_3" &&
          messages[3].at("role").string() == "tool",
          "Order task, summary and recent exchange without invented user text");

    session.begin_continuation();
    add_rounds(4, 8);
    history = session.history();
    plan = plan_compaction(history, history_tokens(history), policy, profile);
    check(plan.prefix == 2 && plan.keep_rounds == 1,
          "Retain a recent exchange after a previous compaction");
    session.replace_prefix(plan.prefix, plan.keep_rounds, "new summary");
    body = Json::parse(request_body(profile, session.history(), "next"));
    const auto& repeated = body.at("messages").array();
    check(repeated.size() == 5 && repeated[0].at("content").string() == "task" &&
          repeated[1].at("content").string() == "new summary" &&
          repeated[2].at("tool_calls").array().front().at("id").string() == "call_7" &&
          repeated[3].at("role").string() == "tool" &&
          repeated[4].at("content").string() == "next",
          "Repeat compaction keeps only the newest tool exchange");
}

void protected_questions() {
    Session session;
    session.begin("task");
    session.append(Kind::Answer, std::string(2000, 'a'));
    session.finish(true);
    session.begin("follow up", true);
    session.begin_round({{"bad", "ask_user", "{}", {}}});
    session.result(0, "ERROR missing question", false);
    auto ask = [&](std::string id) {
        session.append(Kind::Thinking, "reason " + id);
        session.append(Kind::Answer, "clarification " + id);
        session.begin_round({{id, "ask_user", R"({"question": "Which file?"})", {}}});
        session.result(0, R"({"answer":" main.cpp\n","status":"answered"})", true);
    };
    ask("first");
    session.steer("use UTF-8");
    session.begin_round({{"read", "read", "{}", {}}});
    session.result(0, "old output", true);
    session.steer("also test");
    ask("second");
    session.finish(false);

    Compaction policy;
    policy.prompt = "handoff";
    policy.recent_percent = 0;
    Profile profile;
    profile.context = 4096;
    profile.max_tokens = 128;
    auto messages = [&] {
        return Json::parse(request_body(profile, session.history(), "")).at("messages").array();
    };
    const auto before = messages();
    const auto usage = input_usage(session.history());
    check(usage.users == 4 && usage.questions == 2, "Only answered questions are protected");
    auto compact = [&](std::string summary) {
        const auto history = session.history();
        const auto plan = plan_compaction(history, history_tokens(history), policy, profile);
        check(plan.retained == usage.total(), "Budget each protected exchange exactly once");
        const auto after = check_summary(plan, summary);
        session.replace_prefix(plan.prefix, plan.keep_rounds, std::move(summary));
        check(history_tokens(session.history()) == after && input_usage(session.history()).total() == usage.total(),
              "Application and preflight agree after preserving answered questions");
    };
    compact("first summary");
    const auto first = messages();
    check(first == Json::Array{before[0], before[2], before[5], before[6], before[7],
          Json{{"role","assistant"},{"content","first summary"}}, before[10], before[11], before[12]} &&
          session.can_continue_from_tool(), "Split before steering and keep the last answered round intact");
    session.begin_continuation();
    session.append(Kind::Answer, std::string(800, 'b'));
    session.finish(true);
    compact("second summary");
    check(messages() == Json::Array{before[0], before[2], before[5], before[6], before[7],
          before[10], before[11], before[12], Json{{"role","assistant"},{"content","second summary"}}},
          "Recompact both original questions in order, including reasoning, text and IDs");

    session.begin("next");
    session.append(Kind::Answer, std::string(400, 'x'));
    session.finish(true);
    profile.max_tokens = profile.context - static_cast<int>(usage.total());
    const auto full = session.history();
    must_fail([&] { plan_compaction(full, history_tokens(full), policy, profile); });
    check(input_usage(session.history()).questions == 2, "Oversized protected inputs stay intact");
}

void single_batch_compaction() {
    Session session;
    session.begin("original task");
    session.append(Kind::Answer, std::string(1200, 'x'));
    session.finish(true);
    session.begin("inspect both files");
    session.append(Kind::Thinking, "Completed inspection plan.");
    session.begin_round({{"call_a", "read", "{\"path\":\"a\"}", {}},
                         {"call_b", "read", "{\"path\":\"b\"}", {}}});
    session.result(0, std::string(200, 'a'), true);
    session.result(1, std::string(200, 'b'), true);
    session.finish(false);
    session.begin_continuation();
    session.finish(false); // An empty retry checkpoint follows the completed batch.

    Compaction policy;
    policy.prompt = "handoff";
    policy.recent_percent = 5;
    Profile profile;
    profile.context = 4096;
    profile.max_tokens = 128;
    auto history = session.history();
    auto plan = plan_compaction(history, history_tokens(history), policy, profile);
    check(plan.prefix == 2 && plan.keep_rounds == 1 && plan.retains_tool_result,
          "Keep one completed batch even when it has several calls and exceeds recent share");
    auto older = summary_turns(history, plan.prefix, plan.keep_rounds);
    check(older.size() == 2 && older.back().rounds.empty(),
          "Summary request excludes the retained batch");
    session.replace_prefix(plan.prefix, plan.keep_rounds, "summary");
    check(session.can_continue_from_tool(),
          "Empty retry checkpoint does not hide the retained tool result");
    auto body = Json::parse(request_body(profile, session.history(), ""));
    const auto& messages = body.at("messages").array();
    check(messages.size() == 6 && messages[0].at("content") == "original task" &&
          messages[1].at("content") == "summary" &&
          messages[2].at("content") == "inspect both files" &&
          messages[3].at("reasoning_content") == "Completed inspection plan." &&
          messages[3].at("tool_calls").array().size() == 2 &&
          messages[4].at("role") == "tool" && messages[5].at("role") == "tool",
          "Continuation replays both completed call results after the summary");
}

void system_instructions() {
    const std::string personal = "  Personal ☃\r\n\n";
    const std::string rules = "  保留\r\n" + std::string(150000, 'x') + "\n";
    Session session(personal, rules);
    Tokens tokens;
    tokens.recount(session.history());
    const auto cost = message_tokens(personal) + message_tokens(rules);
    check(!session.has_activity(), "Instruction notices are not conversation activity");
    check(tokens.current().context.estimated && tokens.current().context.tokens == cost,
          "Include instructions before the first request");
    for (int prompt : {640000, 943718}) {
        session.begin("task");
        session.append(Kind::Answer, "answer");
        tokens.begin(prompt);
        session.finish(true, tokens.finish({prompt, 1, 0}, session.history()));
        check(history_tokens(session.history()) == prompt + 1, "Count the system prefix once");
    }
    Profile profile;
    profile.context = 1048576;
    profile.max_tokens = 131072;
    Compaction policy;
    policy.prompt = "test";
    policy.recent_percent = 35;
    const auto plan = plan_compaction(session.history(), tokens.current().context.tokens, policy, profile);
    check(plan.retained == cost + message_tokens("task") + 303718,
          "Keep protected instructions outside the recent budget");
    session.replace_prefix(plan.prefix, plan.keep_rounds, "summary");
    check(history_tokens(session.history()) == plan.retained + message_tokens("summary"),
          "Retain instructions after compaction");
    session.reset_measurements();
    const auto body = Json::parse(request_body(profile, session.history(), "next"));
    const auto& messages = body.at("messages").array();
    check(messages.size() == 7 && messages[0] == Json{{"role","system"},{"content",personal}} &&
          messages[1] == Json{{"role","system"},{"content",rules}},
          "Preserve both full instructions across compaction and profile switches");

    Session ordered(" \r\n", "workspace");
    ordered.activate({"Local", "skill"});
    const Json options{{"model","test"},{"stream",true}};
    check(Json::parse(request_body(options, ordered.history(), "task", nullptr, true, "catalog")) ==
          Json::parse(R"({"model":"test","stream":true,"messages":[
              {"role":"system","content":" \r\n"},
              {"role":"system","content":"workspace"},
              {"role":"system","content":"skill"},
              {"role":"system","content":"catalog"},
              {"role":"user","content":"task"}]})"), "Exact instruction order without labels or trimming");
    Session empty("", "");
    check(history_tokens(empty.history()) == 0 && empty.transcript().empty() &&
          request_body(options, empty.history(), "task", nullptr) == request_body(options, History{}, "task", nullptr),
          "Empty files add no cost or message");
}

void large_windows() {
    Compaction policy;
    policy.prompt = "test";
    policy.trigger = 90;
    Profile profile;
    profile.max_tokens = 8192;
    for (int window : {200000, 1048576}) {
        profile.context = window;
        const int threshold = window == 200000 ? 180000 : 943719;
        check(!compaction_due(threshold - 1, policy, profile) &&
              compaction_due(threshold, policy, profile), "Large-window trigger rounding");
        check(threshold + profile.max_tokens < window, "Large-window reply headroom");

        // Exercise a multi-megabyte history without contacting a provider.
        Session session;
        const int recent = threshold * policy.recent_percent / 100;
        int remaining = threshold - recent;
        while (remaining > 0) {
            const int size = std::min(remaining, 10000);
            session.begin(remaining == threshold - recent ? "task" : "older");
            session.append(Kind::Answer, std::string(size * 4, 'a'));
            session.finish(true, size);
            remaining -= size;
        }
        const auto prefix = session.history().turns.size();
        for (int size : {15000, recent - 15000}) {
            session.begin("recent");
            session.append(Kind::Answer, "keep verbatim");
            session.finish(true, size);
        }
        const auto history = session.history();
        const auto plan = plan_compaction(history, history_tokens(history), policy, profile);
        check(plan.prefix == prefix && plan.retained == recent + 5 + 6 * std::int64_t(prefix - 1),
              "Whole-turn retention scales with used context");
        const History older{history.turns.first(plan.prefix), history.inputs};
        const auto body = request_body(profile, older, policy.prompt);
        check(body.size() > static_cast<std::size_t>(threshold - recent) * 4 &&
              body.find("keep verbatim") == body.npos, "Large summary input excludes the tail");
    }
}

void measured_tail() {
    Session session;
    Tokens tokens;
    for (int prompt : {500, 640, 850}) {
        session.begin("message");
        tokens.begin(prompt);
        session.append(Kind::Answer, "answer");
        tokens.append(Kind::Answer, "answer");
        session.finish(true, tokens.finish({prompt, 10, 0}, session.history()));
    }
    const auto history = session.history();
    check(turn_tokens(history.turns.back()) == 210 && history_tokens(history) == 860,
          "Use adjacent usage reports for the recent budget");
    Compaction policy;
    policy.prompt = "test";
    Profile profile;
    profile.context = 32768;
    auto plan = plan_compaction(history, 860, policy, profile);
    check(plan.prefix == 2 && plan.retained == 222, "Retain measured tail and both older inputs");
    session.replace_prefix(plan.prefix, plan.keep_rounds, "summary");
    check(history_tokens(session.history()) == 228, "Invalidate only the replaced prefix");
    session.reset_measurements();
    check(history_tokens(session.history()) == 30, "Invalidate usage on model switch");
}

void project_names() {
    check(project_history_prefix("C:\\Tools\\KeebCode") == "keebcode-", "Windows workspace basename");
    check(project_history_prefix("/projects/Root") == "root-", "System names need no remapping");
    check(project_history_prefix("/projects/My Code") == "my_code-", "Workspace name normalization");
}

void loop_detection() {
    LoopDetector detector;
    detector.begin_generation();
    check(detector.reasoning("A short preface. ") == LoopLevel::None, "Ordinary reasoning is not a loop");
    LoopLevel level = LoopLevel::None;
    for (int i = 0; i < 40; ++i) {
        level = detector.reasoning("I'm ");
        if (level == LoopLevel::Persistent) break;
    }
    check(level == LoopLevel::Persistent, "Short repeated reasoning is caught within a small window");
    detector.begin_generation();
    check(detector.reasoning(std::string(80, '?')) == LoopLevel::Detected,
          "Repeated punctuation raises an early warning");
    check(detector.reasoning(std::string(64, '?')) == LoopLevel::Persistent,
          "Repeated punctuation is interrupted after confirmation");

    detector.begin_generation();
    const std::string paragraph = "Review the existing interface and verify the exact result before continuing. ";
    check(detector.reasoning(paragraph.substr(0, 19)) == LoopLevel::None,
          "Fragment boundaries are not pattern boundaries");
    detector.reasoning(paragraph.substr(19));
    detector.reasoning(paragraph);
    check(detector.reasoning(paragraph) == LoopLevel::Detected,
          "Repeated sentence reaches the warning threshold");
    check(detector.reasoning(paragraph) == LoopLevel::Persistent,
          "Continued repetition reaches the interruption threshold");

    detector.begin_generation();
    std::string long_paragraph;
    unsigned state = 17;
    for (int i = 0; i < 2500; ++i) {
        state = state * 1664525u + 1013904223u;
        long_paragraph += char('a' + (state >> 16) % 26);
    }
    check(detector.reasoning(long_paragraph) == LoopLevel::None,
          "A nonrepeating paragraph stays clear");
    check(detector.reasoning(long_paragraph.substr(0, 1024)) == LoopLevel::Detected,
          "A repeated 256-token window catches a paragraph before it repeats in full");
    check(detector.reasoning(long_paragraph.substr(1024, 256)) == LoopLevel::Persistent,
          "A continued paragraph repeat confirms the loop before 1000 estimated tokens");

    detector.reset();
    for (int i = 0; i < 3; ++i) {
        detector.begin_generation();
        detector.reasoning(std::string(160, 'a') + " unique ending");
        level = detector.finish_reasoning();
    }
    check(level == LoopLevel::Detected, "Reasoning repeated across generations is detected");
    detector.begin_generation();
    detector.reasoning(std::string(160, 'a') + " unique ending");
    check(detector.finish_reasoning() == LoopLevel::Persistent,
          "Reasoning repeated across four generations persists");

    detector.reset();
    for (int i = 0; i < 4; ++i)
        level = detector.tool("read", "{\"path\":\"a\"}", "OK same output", true);
    check(level == LoopLevel::Persistent, "Identical read and result are a persistent tool loop");
    detector.reset();
    for (int i = 0; i < 4; ++i) {
        detector.tool("list", "{\"path\":\".\"}", "OK same listing", true);
        level = detector.tool("search", "{\"query\":\"x\"}", "OK same hits", true);
    }
    check(level == LoopLevel::Persistent, "Alternating tool cycles are detected");
    detector.reset();
    for (int i = 0; i < 4; ++i)
        level = detector.tool("shell", "{\"command\":\"echo changed\"}", "", true);
    check(level == LoopLevel::None, "Successful shell calls can have side effects");
    detector.reset();
    for (int i = 0; i < 4; ++i)
        level = detector.tool("zword_read_symbols", "{\"binary_id\":\"a\"}",
                              "same symbols", true);
    check(level == LoopLevel::Persistent, "Repeated MCP inspection results are detected");
    detector.reset();
    for (int i = 0; i < 4; ++i)
        level = detector.tool("read", "{\"path\":\"a\"}", "OK " + std::to_string(i), true);
    check(level == LoopLevel::None, "Changing results are progress");

    // The real journal examples were split across records in the middle of
    // phrases, so neither a record nor an SSE delta is a loop boundary.
    detector.reset();
    detector.begin_generation();
    const std::string fields = "`PasswordAge`, `AccountExpires`, `PasswordExpires`, "
        "`LogonWorkstation`, `LogonScript`, `ProfilePath`, `HomeDirectory`, "
        "`HomeDirectoryDrive`, `LogonHours`, `LogonCount`, `BadPasswordCount`, "
        "`PasswordLastSet`, ";
    const std::string field_stream = "Initial analysis. " + fields + fields + fields + fields + fields;
    std::size_t field_stop = field_stream.size();
    for (std::size_t offset = 0; offset < field_stream.size(); offset += 97) {
        level = detector.reasoning(std::string_view(field_stream).substr(offset, 97));
        if (level == LoopLevel::Persistent) { field_stop = offset + 97; break; }
    }
    check(level == LoopLevel::Persistent && field_stop < 4096,
          "Repeated field list stops within roughly 1000 estimated tokens");
    detector.begin_generation();
    check(detector.reasoning(field_stream) == LoopLevel::Persistent,
          "A single provider delta can warn and confirm a reasoning loop");

    detector.reset();
    detector.begin_generation();
    const char* thoughts[] = {"Emitting.", "Let me write.", "Done.", "OK.",
        "Hmm.", "Alright.", "Writing.", "Let me emit the tool calls.",
        "Writing the tool calls."};
    unsigned choice = 41;
    std::size_t phrase_bytes = 0;
    level = LoopLevel::None;
    for (int i = 0; i < 100 && level != LoopLevel::Persistent; ++i) {
        choice = choice * 1664525u + 1013904223u;
        const std::string phrase = std::string(thoughts[(choice >> 16) % 9]) + "\n\n";
        phrase_bytes += phrase.size();
        level = detector.reasoning(phrase);
    }
    check(level == LoopLevel::Persistent && phrase_bytes < 4096,
          "Shuffled low-novelty thoughts stop within roughly 1000 estimated tokens");

    detector.reset();
    detector.begin_generation();
    const std::string kdc_cycle =
        "Perhaps 0x10000 refers to a credential flag rather than account control. "
        "I'll inspect the no-padata branch and the structure field at offset 0x118. "
        "The field might instead be UserAccountControl, because the ticket info "
        "copies that value and passes the same record to KdcGetUserKeys. "
        "I need to break this loop by checking known constants, but the supported "
        "etypes bitmask makes me reconsider the same two possibilities. ";
    const std::string kdc_stream = "Earlier useful investigation. " +
        kdc_cycle + kdc_cycle + kdc_cycle + kdc_cycle;
    level = LoopLevel::None;
    std::size_t kdc_stop = kdc_stream.size();
    for (std::size_t offset = 0; offset < kdc_stream.size(); offset += 173) {
        level = detector.reasoning(std::string_view(kdc_stream).substr(offset, 173));
        if (level == LoopLevel::Persistent) { kdc_stop = offset + 173; break; }
    }
    check(level == LoopLevel::Persistent && kdc_stop < 4096,
          "A long self-acknowledged reasoning cycle stops before 1000 estimated tokens");
}
}

void skills_catalog() {
    auto entry = parse_skill_frontmatter("---\nname: alpha\ndescription: First skill.\nlicense: MIT\n---\nBody\n");
    check(entry && entry->name == "alpha" && entry->description == "First skill.", "Parse skill frontmatter");
    auto quoted = parse_skill_frontmatter("---\r\nname: beta\r\ndescription: \"Second: skill\"\r\n---\r\n");
    check(quoted && quoted->description == "Second: skill", "Parse quoted frontmatter with CRLF");
    check(!parse_skill_frontmatter("---\nname: gamma\n---\n"), "Frontmatter requires a description");
    check(!parse_skill_frontmatter("---\nname: delta\ndescription: No close\n"), "Frontmatter requires a closing delimiter");
    check(!parse_skill_frontmatter("---\nname: eps\ndescription: Dup\nname: eps\n---\n"), "Frontmatter rejects duplicate keys");
    check(!parse_skill_frontmatter("---\nname: .bad\ndescription: Bad name\n---\n"), "Frontmatter rejects invalid names");
    check(!parse_skill_frontmatter("No frontmatter\n"), "Plain Markdown has no frontmatter");
    const std::string start = "---\r\nname: alpha\r\ndescription: ";
    const auto split = start + std::string(511 - start.size(), 'x') + "\xe2\x98\x83\r\n---";
    check(parse_skill_frontmatter(split).has_value(), "UTF-8 split across blocks and final delimiter at EOF");
    check(!parse_skill_frontmatter(start + "\xc3\n---\n"), "Incomplete metadata UTF-8 rejected");
    check(!parse_skill_frontmatter(start + std::string(16384, 'x') + "\n---\n"), "Bounded metadata only");
    check(parse_skill_frontmatter(start + "ok\n---\n\xff").has_value(), "Do not parse bytes past the closing delimiter");

    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / "keebcode_skill_test";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root / "skills");
    auto write = [&](const char* name, const std::string& text) {
        std::ofstream out(root / "skills" / name, std::ios::binary);
        out << text;
    };
    write("alpha.md", "---\nname: alpha\ndescription: First skill.\n---\nAlpha body\n");
    write("beta.md", "---\nname: beta\ndescription: Second skill.\n---\n\xff");
    write("gamma.md", "---\nname: not_gamma\ndescription: Mismatched.\n---\nGamma body\n");
    write("plain.md", "Plain body, no frontmatter.\n");
    const auto catalog = scan_skill_catalog(root);
    check(catalog.entries.size() == 2 && catalog.entries[0].name == "alpha" && catalog.entries[1].name == "beta",
          "Catalog lists only frontmatter skills matching their file name");
    check(catalog.skipped == 2, "Catalog counts skipped skill files");
    check(catalog.text == "Available skills:\n- alpha: First skill.\n- beta: Second skill.\n"
          "Use read_skill with the exact name when a listed skill is relevant to the task.",
          "Catalog renders name and description only");
    check(read_skill_text(Json{{"name", "alpha"}}, catalog, root / "skills") ==
          "---\nname: alpha\ndescription: First skill.\n---\nAlpha body\n", "read_skill returns the file verbatim");
    must_fail([&] { read_skill_text(Json{{"name", "gamma"}}, catalog, root / "skills"); });
    must_fail([&] { read_skill_text(Json{{"name", "../alpha"}}, catalog, root / "skills"); });
    must_fail([&] { read_skill_text(Json{{"name", "beta"}}, catalog, root / "skills"); });
    const auto large = std::string("---\nname: beta\ndescription: Second skill.\n---\n") +
                       std::string(1024 * 1024, 'b') + "\r\nEnd";
    write("beta.md", large);
    check(read_skill_text(Json{{"name", "beta"}}, catalog, root / "skills") == large,
          "Full skill across multiple reads");
    std::stop_source cancel;
    cancel.request_stop();
    must_fail([&] { read_skill_text(Json{{"name", "beta"}}, catalog, root / "skills", cancel.get_token()); });
    fs::remove_all(root, ec);

    Session session;
    session.activate({"forced", "Forced body"});
    const auto with = Json::parse(request_body(Json{{"model", "local"}, {"stream", true}},
        session.history(), "Hi", nullptr, true, catalog.text));
    const auto& messages = with.at("messages").array();
    check(messages.size() == 3 && messages[0].at("content").string() == "Forced body" &&
          messages[1].at("content").string() == catalog.text && messages[2].at("content").string() == "Hi",
          "Catalog follows staged skills in the request");
    const auto without = Json::parse(request_body(Json{{"model", "local"}, {"stream", true}},
        session.history(), "Hi", nullptr, true));
    check(without.at("messages").array().size() == 2, "Empty catalog adds no system message");
}

int main(int argc, char** argv) try {
    std::setlocale(LC_CTYPE, "");
    check(argc == 2, "Pass configuration fixture directory");
    parsing();
    workspace_search();
    web_tools();
    readable_html();
    duckduckgo_results();
    bing_results();
    search_limits();
    shell_output();
    editing();
    select_all();
    windows_keys();
    vertical_editing();
    queued_messages();
    selection();
    scrollbar();
    streamed_layout();
    tool_blocks();
    file_changes();
    configuration(argv[1]);
    exact_requests();
    streaming();
    accounting();
    tool_accounting();
    steering();
    compaction();
    long_tool_compaction();
    protected_questions();
    single_batch_compaction();
    system_instructions();
    large_windows();
    measured_tail();
    project_names();
    loop_detection();
    skills_catalog();
    std::cout << "Core checks passed\n";
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
