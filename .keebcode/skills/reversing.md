---
name: reversing
description: Workflow for reversing tasks.
---

# Reverse Engineering 

When reversing a binary you should follow this general workflow. 

## Zword

Use zword MCP as the primary engine for native-binary import, disassembly, decompilation, control-flow recovery, cross-references, call graphs, constant and instruction searches, caller-argument recovery, and value provenance. Do not defer basic static analysis to ad hoc string extraction or an unrelated disassembler when zword can answer the question directly. If zword tools are not exposed during the task then end the task and tell the user to enable them.

Use zword deliberately:

1. Import/identify by path, then reuse the returned `binary_id`.
2. Treat function/string lists and debug information as navigation only.
3. Use `decompile` for broad control/data flow (center large functions on decisive instructions) and `instructions_at` for supporting bytes and branch conditions.
4. Use `xrefs`/`callers`/`callees` for reachability and all callers; `caller_args`, `value_sources`, and `value_uses` for provenance and consumers; and instruction/constant searches for every copy, merge, test, and alternate consumer of security fields or masks.
5. Run `analysis_completeness` before any absence or whole-function safety claim.

When a saved decompilation or graph pin is available, read the pinned artifact first and correlate its pseudocode lines with their instruction addresses and bytes. Continue with live zword queries only for missing evidence or unresolved flow.

Evidence classes: observed bytes, direct branches/calls, and memory accesses are primary; recovered CFG/SSA, caller arguments, and provenance are inferred and require completeness checks; pseudocode, types, names, symbols, strings, comments, and annotations are navigation claims. A partial graph may prove an observed positive path but never the absence of another path or check.

If zword reports `preparing` or `busy`, retry or continue the requested analysis rather than treating the result as empty. Follow pagination and continuation fields when results are bounded.

Inform the user promptly and pause the affected path when zword cannot recover evidence needed for a material authentication transition. Hard-stop conditions include:

- A `failed` response, integrity or hash mismatch, unreadable/corrupt saved artifact, or repeatable internal error.
- Missing or truncated decompilation, incomplete graph path coverage, unrecovered terminators or indirect jumps, or opaque regions that prevent recovery of material control flow.
- Persistent `preparing` or `busy` after reasonable retries.

Do not pause solely because SSA is partial, a call ABI is inferred, or an indirect call target is unresolved when graph path coverage is complete and material branches, retries, and state transitions are recovered. For such localized limitations:

- Record the binary hash, function/address, operation, exact status, saved/live/retry method, unresolved evidence, and affected claims.
- Continue with observed instructions, direct branches/calls, xrefs, caller arguments, value flow, and bounded windows.
- Treat affected provenance and side effects as unresolved. Positive observed paths may be supported, but do not make absence or safety claims that depend on the uncertain data flow.

Escalate to a hard stop only when the unresolved evidence is decisive for identity selection or replacement, proof ownership, validation state, key choice, authorization, or returned output and targeted zword queries cannot resolve it. Report the proposed fallback and its limitations. Do not silently substitute another engine.

After a reported repair, retry the failed operation first and record whether recovery was restored. If fallback is authorized, keep every resulting coverage limitation explicit.

In all static work:

- Prefer observed bytes and direct control/data flow; names, PDB labels, comments, annotations, and decompiler guesses are navigation only.
- Record function entry, decisive call/branch addresses, field offsets, and exact success/failure conditions. Use caller-argument and value origin/use analysis when variables are ambiguous.
- Check CFG/SSA completeness before absence claims; partial graphs support positive paths only. Trace both success and mismatch/error paths.
- Search every caller of decisive binding helpers and prove checks are reachable and mandatory under attacker-controlled requests; helper existence is insufficient.
- In large handlers, inventory back-edges and identity-changing calls before selecting subroutines; a straight-line excerpt is not coverage.
- Find every write/copy/merge/test of security flags, including stack and side storage. Around identity cleanup, inspect save/restore instructions and jumps back to resolution.
- For negative post-proof-stability claims, list every reachable normalization, conversion, mapping, and directory/database lookup through output construction; partial graphs leave the claim unresolved. Only an immutable-identity comparison after the final possible replacement is decisive.

## Recording 

Whilst you are working through a reversing task you should create a WORK.md in the workspace root. WORK.md should be used throughout the task and should be your personal ledger working through the task. This ledger should include an overview of what you are doing, technical details that you have found and hypothesis that you have for the task. It should not be a complete copy of what you see from the zword tools, as those are stored themselves. The WORK.md should really be where you are storing critical contextual information around the technicaul pieces, like binary flows, your hypothesis of what might be worth considering to look at, potential findings for the task. 

If the reversing task is for vulnerabilitity identification then WORK.md should be the working history and then FINDINGS.md should be the detailed document where you cover any potential issue you find. These issues should be split into confirmed and hypothetical. The hypothetical should be added to when you think there could be issues and plan to look into it more so it doesnt get lost. After looking into it and confirming that its present and that its a vulnerabilitiy and not intended functionality then it can move to confirmed. If you look into it and find it to be a dead end then move it into a false positive section with its evidence so that you can keep track of it later. If something is marked as a false positive but then you find new evidence that brings it back into question, then it should move back to hypothetical and be investigated.

Your notes in WORK.md are for you and should contain enough technical information for you to understand the work done. The notes in FINDINGS.md are for me and for each item raised should contain an overview of the potential issue, the technical proof of the issue, how the issue could be triggered and the impact of the issue. You will be working with constrained context windows so you must record often to ensure that technical detail does not get forgotten.
