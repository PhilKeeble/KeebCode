# Bing and DuckDuckGo HTML for coding documentation

1 January 2027 · KeebCode Linux Docker image

In the initial comparison, [DuckDuckGo HTML](https://html.duckduckgo.com/html/) found all ten target pages in the first two positions. Nine ranked first. Bing found one target at rank nine. The first five queries repeat the original Bing trial. The other five were selected before running the comparison on those queries.

**Decision.** Start with DuckDuckGo and return up to 10 results from one page. Try Bing once on a recognized CAPTCHA, HTTP 403 or 429. The two-page DuckDuckGo experiment below roughly doubled the median result size and found no additional targets.

## Readable fetch comparison

All **11 pages fit in one result each** at the 39,000-byte budget of a 312k context. Only two complete HTML documents fit. The decoded HTML bodies totalled 855,800 bytes. Default results totalled 114,957 bytes including the `OK` lines, a reduction of **86.6%**. This measures how much text the model receives. Local HTML conversion still downloads the source.

| Documentation | Server format on default fetch | HTML bytes | Result bytes | Estimated tokens |
|---|---|---:|---:|---:|
| [Microsoft Learn VirtualAlloc](https://learn.microsoft.com/en-us/windows/win32/api/memoryapi/nf-memoryapi-virtualalloc) | Markdown | 65,645 | 12,327 | 3,082 |
| [Microsoft Learn WinHttpSendRequest](https://learn.microsoft.com/en-us/windows/win32/api/winhttp/nf-winhttp-winhttpsendrequest) | Markdown | 70,489 | 17,306 | 4,327 |
| [CMake add_executable](https://cmake.org/cmake/help/latest/command/add_executable.html) | HTML | 24,174 | 3,963 | 991 |
| [cppreference std::vector](https://en.cppreference.com/cpp/container/vector) | HTML | 184,715 | 9,995 | 2,499 |
| [curl_easy_setopt](https://curl.se/libcurl/c/curl_easy_setopt.html) | HTML | 90,522 | 29,653 | 7,414 |
| [cppreference std::jthread](https://en.cppreference.com/cpp/thread/jthread) | HTML | 68,220 | 3,869 | 968 |
| [CMake documentation](https://cmake.org/documentation/) | HTML | 52,714 | 2,342 | 586 |
| [CMake target_link_libraries](https://cmake.org/cmake/help/latest/command/target_link_libraries.html) | HTML | 65,251 | 15,992 | 3,998 |
| [cppreference std::filesystem::path](https://en.cppreference.com/cpp/filesystem/path) | HTML | 172,857 | 10,074 | 2,519 |
| [CURLOPT_TIMEOUT](https://curl.se/libcurl/c/CURLOPT_TIMEOUT.html) | HTML | 9,305 | 2,501 | 626 |
| [Git restore](https://git-scm.com/docs/git-restore) | HTML | 51,908 | 6,935 | 1,734 |

The first heading of VirtualAlloc started at HTML byte 26,388. Its first raw chunk ended at 38,969 bytes during the return value section. The Markdown response contained the entire article, including remarks and requirements. Both Microsoft pages returned `text/markdown` for the ordinary URL with `Accept: text/markdown, text/html;q=0.9, */*;q=0.1`. An explicit `Accept: text/markdown` produced identical bodies. The [advertised VirtualAlloc Markdown link](https://learn.microsoft.com/en-us/windows/win32/api/memoryapi/nf-memoryapi-virtualalloc?accept=text/markdown) also matched exactly.

For the comparison, curl downloaded the public targets in the KeebCode Linux image, using compression, `KeebCode/0.1`, no redirects and the preferred Accept value. We captured HTML separately for the two Microsoft Learn pages served as Markdown. A loopback HTTPS fixture replayed the bodies with gzip and their original media types. A scripted local chat supplied the search and fetch calls to the packaged C++ client. The fixture checked one GET per call. Token estimates divide each result's UTF-8 byte count by four and round up, excluding tool definitions and message overhead.

Forcing HTML via the fetch headers gave 10,251 bytes for VirtualAlloc and 14,446 for WinHttpSendRequest. Across the eleven HTML conversions, all 36 preformatted blocks matched after stripping markup, decoding entities, treating nonbreaking spaces as ordinary spaces and ignoring surrounding newlines. Both native Markdown responses retained their code blocks and all 44 table rows between them. Two raw fetches reassembled the exact VirtualAlloc HTML. These checks cover static documentation. They do not measure model accuracy or pages rendered by JavaScript.

## Twenty-second spacing

The packaged client used the default minimum of 20 seconds between search starts in this trial. The same ten documentation queries ran in the order shown below. No live model was involved.

| Run | DuckDuckGo CAPTCHAs | Searches using Bing | Targets found |
|---|---:|---:|---:|
| Initial DuckDuckGo HTML comparison | 0/10 | 0/10 | 10/10 |
| Rapid C++ trial | 5/10 | 5/10 | 5/10 |
| C++ trial with 20-second spacing | 10/10 | 10/10 | 1/10 |

The paced trial began about five minutes after the rapid trial ended. DuckDuckGo challenged the first query and every subsequent query. The run took 180.5 seconds. Bing returned ten links per search and found the vector reference at rank nine. Fetching that link took about 0.1 seconds during the search interval. The nine wait notices and all fallback notices stayed out of the chat payload.

The interval did not clear the challenges in this run. The runs shared an environment and happened in sequence. Prior requests could still have affected later responses, so this comparison cannot establish DuckDuckGo’s rate limit, the length of any cooldown or the effect of spacing on a fresh session.

In a separate loopback test, the client issued two searches from a single assistant turn. The test server delayed its first response by 1.5 seconds and measured **20.005 seconds between request starts**. Esc cancelled the wait for a third search in 17 ms with no third GET.

## Packaged C++ verification

After the switch, a second run used the same ten queries in order, with scripted local chat and real web requests. DuckDuckGo presented CAPTCHAs on **searches 4, 7, 8, 9 and 10**. Searches 5 and 6 succeeded after the first challenge. Every fallback produced ten links. None included the target. DuckDuckGo found all five targets on the searches it answered.

| Search | Query | Results from | Target rank | Links | Tool ms | Bytes |
|---|---|---|---:|---:|---:|---:|
| 1 | `CMake add_executable documentation` | DuckDuckGo | 1 | 9 | 563 | 3610 |
| 2 | `cppreference std::vector` | DuckDuckGo | 1 | 10 | 515 | 3605 |
| 3 | `curl_easy_setopt man page` | DuckDuckGo | 2 | 10 | 515 | 3591 |
| 4 | `C++ std::jthread reference` | Bing after CAPTCHA | — | 10 | 305 | 2422 |
| 5 | `CMake documentation` | DuckDuckGo | 1 | 10 | 595 | 3285 |
| 6 | `CMake target_link_libraries documentation` | DuckDuckGo | 1 | 7 | 547 | 2781 |
| 7 | `cppreference std::filesystem::path` | Bing after CAPTCHA | — | 10 | 273 | 2139 |
| 8 | `CURLOPT_TIMEOUT libcurl documentation` | Bing after CAPTCHA | — | 10 | 241 | 2602 |
| 9 | `WinHttpSendRequest documentation` | Bing after CAPTCHA | — | 10 | 273 | 2874 |
| 10 | `git restore documentation` | Bing after CAPTCHA | — | 10 | 418 | 2424 |

The ten searches ran consecutively in about five seconds. Two separate `web_fetch` calls followed searches 1 and 2 and are excluded from the numbering. The CMake page fit in one response. The vector reference returned `PARTIAL next_byte_offset=38969`. Each fallback notice appeared in the local transcript and stayed out of the chat payload. The two web tool definitions used 522 bytes together.

The first comparison had no challenges. This short run cannot establish what triggered them or predict their frequency during interactive use. As an independent check, replaying the original DuckDuckGo HTML result sections through the packaged parser offline reproduced all 93 first-page records byte for byte.

## Initial comparison with up to 20 results

Each query links to the target chosen for scoring. Rank starts at one and a dash means the target was absent. Matches require the same host and path, ignoring the query string, fragment and trailing slash. Other useful matches can score as misses. For example, DuckDuckGo placed a [mirror of the curl man page](https://linux.die.net/man/3/curl_easy_setopt) before the official curl page.

The count columns show distinct URLs. DuckDuckGo’s two-page count is before applying KeebCode’s 20-result cap. Fetch refers to the first raw response chunk for the target.

| # | Query and target | Bing rank | DDG rank | Bing count | DDG first page | DDG both pages | First fetch |
|---|---|---:|---:|---:|---:|---:|---|
| 1 | [`CMake add_executable documentation`](https://cmake.org/cmake/help/latest/command/add_executable.html) | — | 1 | 10 | 6 | 20 | Complete |
| 2 | [`cppreference std::vector`](https://en.cppreference.com/cpp/container/vector) | 9 | 1 | 10 | 10 | 25 | Partial, before body |
| 3 | [`curl_easy_setopt man page`](https://curl.se/libcurl/c/curl_easy_setopt.html) | — | 2 | 10 | 10 | 23 | Partial, includes body |
| 4 | [`C++ std::jthread reference`](https://en.cppreference.com/cpp/thread/jthread) | — | 1 | 10 | 10 | 24 | Partial, includes body |
| 5 | [`CMake documentation`](https://cmake.org/documentation/) | — | 1 | 10 | 10 | 22 | Partial, includes body |
| 6 | [`CMake target_link_libraries documentation`](https://cmake.org/cmake/help/latest/command/target_link_libraries.html) | — | 1 | 10 | 7 | 21 | Partial, includes body |
| 7 | [`cppreference std::filesystem::path`](https://en.cppreference.com/cpp/filesystem/path) | — | 1 | 10 | 10 | 22 | Partial, before body |
| 8 | [`CURLOPT_TIMEOUT libcurl documentation`](https://curl.se/libcurl/c/CURLOPT_TIMEOUT.html) | — | 1 | 20 | 10 | 25 | Complete |
| 9 | [`WinHttpSendRequest documentation`](https://learn.microsoft.com/en-us/windows/win32/api/winhttp/nf-winhttp-winhttpsendrequest) | — | 1 | 20 | 10 | 25 | Partial, includes body |
| 10 | [`git restore documentation`](https://git-scm.com/docs/git-restore) | — | 1 | 10 | 10 | 24 | Partial, includes body |

Bing returned the same ten URLs in the same order for all three CMake queries. The two queries beginning with `cppreference` also produced identical Bing lists. As a control, repeating queries 1 and 2 with `+` in place of `%20` for spaces kept all ten Bing URLs in the same order for each query. Both spellings showed the full query in Bing’s page title.

All ten targets opened directly with the packaged C++ `web_fetch`. Two fit in one response. Of the eight partial responses, six included the start of the HTML body. For `std::vector` and `std::filesystem::path` the first 38,969 bytes ended before `<body`. This remains a cost of raw HTML even when the target is easy to find.

## Time and context cost

| Measurement | Bing tool | DDG first page | DDG both pages |
|---|---:|---:|---:|
| Targets found | 1/10 | 10/10 | 10/10 |
| Targets ranked first | 0/10 | 9/10 | 9/10 |
| Lists with 20 delivered results | 2/10 | 0/10 | 10/10 |
| Median time | 337 ms | 617 ms | 1,106 ms |
| Median formatted result | 2,400.5 bytes | 3,575 bytes | 7,326 bytes |
| Approximate median tokens | 600 | 894 | 1,832 |

Bing time is the recorded C++ tool duration. DuckDuckGo time is curl transfer time including connection setup, with GET and POST times added for each two-page measurement. It excludes offline parsing and fixture time. Latencies are indicative, with a single measurement per query and no model latency. Token estimates divide the UTF-8 size of the tool result by four, excluding tool definitions and message overhead.

| # | Bing ms | DDG GET ms | DDG both ms | Bing bytes | DDG GET bytes | DDG both bytes | Descriptions clipped out of 20 |
|---|---:|---:|---:|---:|---:|---:|---:|
| 1 | 305 | 754 | 1207 | 2379 | 2348 | 7820 | 18 |
| 2 | 322 | 534 | 1137 | 2139 | 3484 | 7104 | 14 |
| 3 | 321 | 566 | 985 | 2557 | 3739 | 7465 | 14 |
| 4 | 353 | 699 | 1107 | 2422 | 3732 | 7361 | 17 |
| 5 | 273 | 560 | 948 | 2379 | 3285 | 6948 | 12 |
| 6 | 563 | 957 | 1353 | 2379 | 2781 | 7983 | 14 |
| 7 | 337 | 662 | 1172 | 2139 | 3666 | 7291 | 16 |
| 8 | 337 | 561 | 952 | 5888 | 3840 | 7243 | 14 |
| 9 | 466 | 571 | 985 | 5804 | 3386 | 7479 | 9 |
| 10 | 354 | 683 | 1104 | 2424 | 3737 | 6746 | 9 |

Every two-page DuckDuckGo result included 20 distinct URLs, complete titles and nonempty descriptions. The formatter clipped 137 of 200 descriptions. The largest list used 7,983 of 8,192 bytes. No search pagination appeared in the formatted output.

## How the comparison ran

1. Run the packaged Linux C++ `web_search` against Bing with `count=20` and the existing one-page follow-up when offered. A scripted loopback chat fixture supplies each query and records the tool replies. Use a temporary home and history.
2. From the same image, GET `https://html.duckduckgo.com/html/?q=<percent-encoded query>` with curl, the same `KeebCode/0.1` user agent, compression, 8-second connect timeout, 20-second total timeout and no redirects or cookies. Submit the returned Next form once to the same endpoint by POST. All 20 requests returned HTTP 200 and parseable result cards. There were no challenges or ad cards in this run.
3. Extract each organic card’s `result__a` and `result__snippet`, strip inline markup, decode HTML entities and resolve wrapped `uddg` destinations locally. The first pages used wrapped links and the second pages supplied direct links. No tracking URL was fetched.
4. Replay those captured fields as escaped search cards through the [loopback HTTPS fixture](../../tests/web_flow.py) in the markup the original Bing parser accepted. This exercised KeebCode’s C++ URL checks, deduplication, [result formatter](../../src/tools/Search.cpp) and session link handling before the DuckDuckGo implementation. Check order, titles, URLs, the 240-byte description limit and the 8 KiB total on both the first-page and combined lists.
5. Stop the fixture, remove its temporary trust and resume the test history with normal TLS in a new process. Verify resume makes no requests. Use [web_fetch](../../src/tools/Web.cpp) for each exact target once with a 312,000-token context and no redirects.

This measures a small set of English documentation searches from one environment. Search rankings, latency and challenge rates can vary. The trial used no live model or native Windows client. It does not measure which queries a model would write or which links it would choose.
