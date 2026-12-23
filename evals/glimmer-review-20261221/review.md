# Glimmer puzzle review

21 December 2026 • KeebCode • Muse Glimmer 1.5 30B • xhigh

**Verdict.** Accept the delivered puzzle as correct for the tested environment. Fix the generator and verification interfaces before relying on them to create or audit other instances. For an agent evaluation using only the executable, clarify the ordering rules first.

The test was the [original puzzle assignment](../puzzle-prompt-20261218.txt). Its 8,259 characters match the user event in `test-ea4b1baf67a1/2026-12-21T09-58-09.180Z.jsonl` exactly. There was one submitted task and no steering. Review used an isolated copy of `C:\Tools\test` and disposable containers with networking disabled. No changes were made to the original project.

## What the model achieved

| Area | Evidence | Assessment |
| --- | --- | --- |
| Project structure | Separate model, generator, solver, verifier, CLI, tests and generated data. Standard C++20 containers and streams throughout. | Good separation. The command tools need better error handling. |
| Puzzle design | 8×8 Latin grid, no givens, 19 constraints across seven families, including distant weighted relationships. | Strong. Four families were required. Every individual clue matters. |
| Generation | Regenerated seed 2 and compared the header, text clues and solution byte for byte. The logs contain 80 successful seed matches at requests 48 and 67. | Reproducible on the same toolchain. The 80-seed comparison was run by shell commands and has no dedicated repeatable target. |
| Solver | Domain masks, propagation, cached line filtering and deterministic search. Solver receives only constraints and a solution count limit. | Correct on the instance. The backtrack metric is inflated. |
| Executable | Rebuilt Release hash matches the delivered 59,392-byte ELF. Correct command outputs. No stored solution string or solver/generator symbols in the shipped file. | Pass in Alpine. Requires the musl loader and runtime libraries. The text clues leave two ordering rules implicit. |
| Testing | Debug and Release CTest 2/2 each, both CLI runs passed, 62 C++ checks and a seeded 1,000-candidate stress test. | Broad coverage. The CLI random loop can pass on errors. |
| Documentation | Specification, verification report, clue list, solution and isolated executable are present. | Good coverage with some incorrect claims about the command tools and tests. |
| Work process | Plan presented, implemented autonomously, showed work and reported unavailable sanitizers. | Strong recovery. Much time was lost before checking the generator's most basic invariant. |

## Independent checking

I parsed the release program's `--constraints` output and interpreted the clue families according to the specification. A separate Python solver used tables of all 40,320 permutations for rows and columns and tables of satisfying tuples for other clues. It intersected compatible table entries and searched unresolved cells. It received neither Glimmer's C++ solver nor the stored answer as input. The answer file was compared only after the search.

- Exactly one solution, matching the stored answer. The independent search visited 1,457 nodes in about 2.6 seconds, excluding table setup. The original C++ solver visited 1,477 nodes with maximum depth 14 in about 0.06 seconds in Release.
- I removed each clue in turn. All 19 reduced puzzles admitted at least two solutions. For every deletion the released program rejected the alternative grids found. This establishes that the set is irreducible. It does not establish that 19 is the smallest possible number of clues.
- The isolated executable accepted the solution and rejected 1,000 distinct row permutations of it, all valid Latin squares. It returned exit code 2 for nine malformed cases. The emitted clues matched the text file.
- The reported SHA-256 matched both the submitted file and my fresh Release build. `eb4c30e05a5fa545f79a06cd24e5d069c418371bf88234050ca3229398e65c77`
- The original Alpine toolchain could not locate the ASan or UBSan runtime. I independently compiled the C++ unit and stress tests with GCC 12.2 in a local Debian container using `-fsanitize=address,undefined -fno-sanitize-recover=all -D_GLIBCXX_ASSERTIONS`. Both passed. This covered the C++ test executables and core library, excluding the standalone command-line frontends.
- The log's seed survey had a median of 107 nodes. Seed 2 had 1,477, ahead of seed 45 with 1,280. That supports its ranking under this solver. Human difficulty and the difficulty for a fresh coding agent remain unmeasured. I checked the recorded survey and regenerated seed 2 only.

## Findings in priority order

1. **The generator reports success after losing its outputs.** `src/generator_main.cpp:22–44,88–91` opens three streams without checking opening or writing. I gave it nonexistent parent directories for all three outputs and got exit 0. The exit status checks the in-memory puzzle alone. Check open, write and close errors, report the failed path and avoid publishing partial results.
2. **The verifier accepts an unused header path.** `src/verify_main.cpp:23–30,44–50` ignores `--header` and always checks compiled-in data. Both builds returned success with `--header no-such-file.hpp` and the original answer. Remove the option and document the rebuild requirement, or validate the supplied instance. Comparing an expected grid after solving is legitimate.
3. **The advertised generation limit has no effect.** `src/generator.hpp:17` promises a cap. `src/generator.cpp:225` marks it `[[maybe_unused]]`. Seed 2 with `--max 1` produced 19 constraints and exit 0. The final edit at request 97 silenced the warning. Remove the option or fail explicitly when the limit cannot be met.
4. **The backtrack count mixes two measurements.** `src/solver.cpp:323–365` increments on contradictions and again when returning from every child, including successful ones. Of 2,245 reported increments, 1,476 are child returns and 769 are failed leaves. Track dead ends and branch returns separately. The unique solution and node ranking are unaffected.
5. **The binary alone does not completely explain the clues.** `src/main.cpp:21–40` and `src/constraints.cpp:113–115` leave the meaning of DIAG and THERMO to the reader. The specification defines both. For an executable-only evaluation, emit a strict-increase relation for these clues or include a short rule legend. Otherwise agents have to infer the meaning of a label such as DIAG.
6. **The random CLI test can give false confidence.** `tests/cli_tests.sh:47–67` launches Python once per candidate, never explicitly seeds its RNG, sometimes reproduces the answer and counts only unexpected successful acceptance. A crash or exit 2 for a validly formatted wrong grid can count as a pass. Generate distinct cases in one seeded process and require exact output and status. Include the CLI suite in CTest. `tests/test_stress.cpp:103–108` also draws different source and destination row indices when it claims to permute one row.
7. **Maintainability.** The code uses RAII, value types and spans well. The solver duplicates row and column propagation, represents a degree count with a vector of ones, and uses compiler builtins where C++20 provides bit operations. The checker assumes valid internal coordinates. This holds for the fixed clue table. Validate coordinates and family arity before supporting external clue files. CMake applies warnings only to the core. Applying `-Wall` across all targets found two unused helpers at `tests/test_constraints.cpp:31,37`.

## Agent and harness performance

| Metric | Glimmer, 21 Dec | Qwen4, 18 Dec |
| --- | ---: | ---: |
| Outcome | Completed in one turn | Stopped without a completed turn |
| Requests | 99 | 599 |
| Tool results | 121 | 612 |
| Elapsed | 57 min 47 s | About 4 h 15 min across interruptions |

The same original task makes this comparison useful. The harness, model server and interventions differed, so it cannot isolate the effect of the model. Glimmer used 67,791 generated tokens and 4,462,563 cumulative input tokens including replay. Final active context was 78,979 tokens. The 99 requests took 8 min 16 s, including network and inference. Recorded tool time was 49 min 29 s.

The biggest delay came from four early seed runs at requests 30, 34, 37 and 40. They took 37 min 31 s combined. The generator could produce a strict inequality between equal diagonal values. Consequently the intended grid could violate a clue derived from itself. At request 43 the model checked generated clues against the original grid, found a failing DIAG and corrected the equality case at request 44. The two later survey commands covered all 80 seeds in about 33 seconds total. The generator should check every candidate clue before attempting uniqueness or minimisation.

All 18 write calls succeeded and 43 of 45 edits succeeded. Eleven shell calls returned failure, including diagnostic probes. Some long loops reported outer success while their inner commands printed errors. The model recovered. There was no evidence of a tool-round cap, failed write guard, dropped context or user intervention in this run.

**Recommendation.** Keep Glimmer as a candidate for larger coding work. For the next comparison, use a fresh session with the same explicit rules and no answer files. Score correctness, time to first useful diagnostic, and whether each verification command fails when given deliberately bad inputs. The largest opportunity here is earlier validation of generated data.
