---
name: vr-authentication
description: Details for how to identify authentication and authorization related vulnerabilities within binaries.
---

# Authentication Logic Audit Instructions

## Purpose

Use these instructions to review authentication, authorization, identity mapping, credentials, tickets, tokens, certificates, trust, or policy logic in native binaries and libraries. Find cases where the selected, authorized, or returned identity is not cryptographically and semantically bound to the proof identity. Stay within the user-authorized product, deployment, and trust-boundary scope.

## Audit independence and anti-anchoring

User hypotheses, reports, symbols, annotations, and prior conclusions are leads, not substitutes for independent coverage. The audit must be able to find an unmentioned mechanism.

Before concentrating on any proposed bug, independently build a transaction map from untrusted input to the final security result. At minimum, enumerate:

- Every input dispatcher and every context in which a field or numeric identifier is interpreted.
- Every operation that can select, resolve, replace, canonicalize, alias, or re-look up an identity.
- Every proof-verification and policy checkpoint.
- Every loop, retry, fallback, back-edge, recursive call, and re-entry into an earlier phase.
- Every security-relevant flag or cached result that survives between phases.
- Every final ticket, token, session, credential, authorization-data, or reply-key constructor.

Conversation order must not determine coverage. After the main analysis, independently challenge other inputs, attributes, modes, retries, and transitions that choose identity, proof, key, policy, or output. Candidate closure is not coverage; apply completion gates to the top-level state machine and unsuggested paths. After a finding, sweep sibling handlers sharing its dispatcher, state, helpers, flags, retries, or output constructor.

## Explicit non-goals

The user is not interested in:

- Fuzzing, mutation campaigns, corpus generation, coverage-guided testing, or broad malformed-input testing.
- Memory-corruption bugs, including overflows, underflows, use-after-free, double-free, type confusion, out-of-bounds access, uninitialized memory, or similar implementation flaws.
- Crash-only denial of service, parser robustness issues, or speculative memory-safety findings.
- Broad cross-build differential testing unless the user specifically requests it.

Do not spend audit time on those areas. A parser anomaly is in scope only when it produces a deterministic authentication or authorization logic failure, such as accepting the wrong identity, proof, key, policy, or security context.

## Core security model

For every authentication flow, identify these values separately and track their provenance:

1. **Requested identity** — the principal, account, subject, service, tenant, realm, or resource named by the request.
2. **Resolved identity** — the directory or database object selected after normalization, mapping, alias resolution, or lookup.
3. **Proof identity** — the certificate, key, password-derived key, ticket, token, authenticator, signature, or secure-channel identity that supplies proof.
4. **Authorization identity** — the SID, groups, claims, roles, policy object, or access token used for the decision.
5. **Cryptographic key identity** — the account or object from which a verification, decryption, signing, reply, or session key originates.
6. **Returned identity** — the principal and authorization data placed in the resulting ticket, token, credential, session, or response.

The primary invariant is:

> The resolved, proof, key, authorization, and returned identities must remain bound to the same intended security principal, unless an explicitly authorized delegation or translation step is validated.

Do not treat a successful signature, certificate chain, checksum, ticket decryption, or directory lookup as sufficient by itself. Determine exactly which identity that check authenticates and whether that is the identity later authorized and returned.

## Mandatory analysis method

### 0. Recover the complete authentication state machine first

Start at the externally reachable transaction handler, not at the helper whose name sounds security-relevant. Model the transaction as phases and transitions, including backward transitions:

1. Parse and dispatch inputs.
2. Select or resolve an initial identity.
3. Acquire and verify proof.
4. Normalize, canonicalize, map, or translate identity.
5. Apply policy and construct authorization state.
6. Construct the returned security result and select the key that protects it.

For every transition, record which identity object and proof object enter and leave the phase. Mark all transitions that go back to an earlier phase. A backward transition after proof verification is automatically high priority because it may select a new identity while preserving validation state from the old one.

Enumerate all of the following before making a safety claim:

- Direct and indirect calls to lookup, normalization, canonicalization, alias, mapping, and conversion routines.
- Calls to those routines that occur after any proof, chain, checksum, signature, password, ticket, or token has already been accepted.
- Loops, `goto`-style retries, fallback blocks, error-recovery paths, and calls that re-enter the top-level resolver.
- Objects that are freed, zeroed, replaced, or repopulated while stack locals, side structures, cached flags, or output parameters remain live.
- Security state copied out before cleanup and merged back after another lookup.

Do not assume a retry is safe because the main structure is cleared. Explicitly search for values saved in locals or side structures and later copied, OR-ed, unioned, or restored into the replacement object.

### 1. Recover context-specific protocol and selector semantics

- Establish each field's meaning from code and authoritative specifications in every message, direction, phase, version, compatibility mode, and legacy format; names, symbols, comments, and common use are not evidence.
- Treat numeric/algorithm selectors as full-width signed and unsigned attacker domains. Enumerate all accepted values, including negative, reserved, internal, no-transform, sentinel, alias, legacy, and provider-defined values; do not dismiss recognized values as malformed.
- Locate every provider/algorithm registry and descriptor. Record selector, sizes, flags, and initialize, transform, verify, encrypt, decrypt, finish, and cleanup callbacks. A missing operation must fail closed unless another mandatory check supplies the same property.
- Trace wrappers through actual callback branches. Prove success means the requested transform and integrity/proof occurred; helper success, parsed output, or a non-null callback is insufficient.
- Cross-product selectors with each wrapper, armor/tunnel, inner/outer message, retry, fallback, and compatibility transition. Reapply allow-lists and proof policy after unwrap/re-entry.
- Before closure, whole-binary search every security-relevant identifier and reconcile every reachable hit, including outside named helpers. Legacy/compatibility handlers remain active until disproved.
- Include independently accepted optional elements even if documented as exclusive. Test legacy/current elements alone and together in both orders, duplicates, and identity/proof disagreements.

For each element record context (message/direction/phase), parser, trust protection, identity/key/flag/policy output, and coexistence with modern, legacy, duplicate, or alternate elements. A dispatcher remains open until every identifier hit and recognized element is reconciled and every pair affecting identity, proof, key selection, validation state, or policy is composed.

### 2. Mandatory ordered-input composition gate

Handler coverage is not dispatcher coverage. For every repeated, optional, or independently processed collection:

- Treat each accepted numeric identifier as distinct until code proves identical parsing, state mutation, proof ownership, policy, and output-key behavior. Never generalize across modern, legacy, alias, or sibling identifiers merely because they share a family or handler.
- Enumerate every producer, iterator, helper, direct walk, copy/replace, unwrap, retry, and consumer, including code bypassing the common helper.
- For each element/context record parser/trust, match semantics, shared state read, success/pre-failure writes, rollback, and identity/proof/key/policy/output owner.
- Snapshot state after each element. Side effects survive unless instructions prove they are cleared, restored, or recomputed.
- Compose overlapping pairs: each alone, both orders, duplicates, conflicts, modern/legacy, outer/inner, success→failure, and failure→later processing. Include identity-A/proof-B, inherited trust skipping B, name/certificate disagreement, and post-validation proof replacement. Add triples when A changes B and C consumes it.
- Trace to the final result; handler return, proof success, and error construction are not closure boundaries.
- Workstream partitioning does not partition transaction state; the primary must perform a cross-workstream pass.
- Preserve element/effect and composition matrices in the coverage register for every traversal, relevant order/duplicate/failure case, and final consumer. A missing cell remains open.

Do not close a dispatcher because handlers look safe, helper calls or identifiers were enumerated, no worker found a candidate, or its CFG is complete. A negative result closes only the exact identifier pair, order, context, and compatibility mode examined. Partial discovery, unreconciled direct walks, or an incomplete matrix prohibit dispatcher-level safety claims.

### 3. Track state and provenance across the complete call chain

- Start at the top-level request handler and follow the same state object through parsing, normalization, mapping, proof verification, policy, ticket/token construction, and reply encryption.
- Track structure fields and flags by offset when types are incomplete.
- For every security-relevant flag, identify exactly where it is set, cleared, copied, tested, and preserved across retries.
- Pay special attention to generic flags such as `mapped`, `trusted`, `strong`, `validated`, `local`, `canonical`, `explicit`, or `skip-check`. Determine which object earned the flag.
- If a certificate, key, account, ticket, token, or identity context is replaced, require all dependent validation state to be cleared or recomputed.
- Treat retained flags after object replacement as a high-priority confusion candidate.

Assign an **identity epoch** to each resolved-object instance. Increment the epoch whenever code performs another lookup, repopulates a cleared identity structure, follows an alias, canonicalizes through a directory attribute, changes namespace, or replaces the proof object. Security state must be recorded as belonging to a tuple, not as an unowned Boolean:

> `(validation meaning, resolved immutable identity, proof identity or digest, identity epoch, check that earned it)`

Any later consumer that cannot establish that all tuple components still match is a candidate. In particular, a flag must not be treated as transaction-wide merely because it is stored in a request-wide structure.

Search instruction-level data flow for every copy or merge of security state, including:

- Bitwise OR/AND operations on flag words.
- Copies through stack locals, output parameters, temporary structures, exception/retry contexts, and cached transaction objects.
- Save-before-free and restore-after-lookup patterns.
- Partial structure clears that leave adjacent flags, pointers, counters, or side allocations unchanged.
- Flags recomputed for one object and then applied after another object is installed.

### 3a. Audit identity round trips and directory-derived re-entry

Treat identity processing as a directed graph, not a single lookup. Explicitly search for round trips of the form:

> untrusted name → object A → name/alias attribute read from A → conversion or parsing → new lookup → object B

This pattern is security-critical even when each individual lookup is correct. The required invariant is that the round trip reaches the same immutable identity, not merely a textually related name.

For every identity-bearing attribute read from a resolved object:

- Determine who can write it under realistic ACLs, ownership rules, self-write rights, object-creation rights, or delegated administration.
- Track every parser applied to it, including delimiters, suffixes, realm/domain markers, path separators, case folding, escaping, truncation, compatibility rules, and changes of name type or parser context.
- For each resolver, enumerate every queried attribute, index, and name form in exact priority/fallback order. Test whether identical text can select distinct immutable objects across namespaces.
- Require a fixed point: canonical or directory-derived normalization must return the original immutable ID (object ID, SID, GUID, tenant ID, or database key); name equality is insufficient.
- Treat a change from A to B after proof for A as a vulnerability candidate unless the transition is an explicitly authorized delegation and all security state is recomputed for B.

Do not limit this analysis to attributes normally described as authentication attributes. Ordinary account names, display aliases, DNS names, email-style names, tenant or realm suffixes, service identifiers, canonical names, and compatibility aliases become authentication inputs when code feeds them back into a resolver.

### 4. Verify the final binding, not just intermediate checks

Locate the last check before the security result is created. Confirm that it compares or otherwise binds the current proof object to the final selected identity.

The last proof check is not necessarily the final binding. After locating it, continue to the output constructor and enumerate every intervening identity transformation, lookup, canonicalization, policy lookup, and retry. If the resolved identity changes after the last proof check, the previous check is stale by definition and must be repeated against the new identity or tied to it through an immutable identifier.

Specifically inspect:

- Early-success and short-circuit branches.
- Validation skipped because an earlier mapping or lookup succeeded.
- Flags that cause a verifier to return success without examining its current input.
- Error translations, compatibility retries, and `not supported` results converted to success.
- Retry paths that clear only part of an identity structure.
- Post-verification canonicalization or name conversion that re-enters an account/object resolver.
- A directory-derived name that is parsed more aggressively than the original request name.
- Per-request flags used as though they were per-object proof after an object change.
- Separate helpers for name, DNS, UPN, SID, public-key, issuer/serial, explicit mapping, or alternate identifiers.
- Policy checks that use a different account, descriptor, token, or claims object from the one authenticated.

After the final check, trace which identity and key are passed into ticket/token construction and which key protects the reply. A bypass is not fully characterized until both the output identity and the attacker's ability to use or decrypt the result are established.

### 5. Search systematically for authentication-confusion patterns

Prioritize:

- Identity selected from one input and proof accepted from another.
- Verification key selected from a different account than the returned identity.
- Certificate mapping performed on one certificate while signature proof comes from another.
- A valid ticket/token used to authorize data from a different ticket/token.
- Caller-controlled optional elements that enable, request, or suppress a security check.
- Legacy/current format mixing and ambiguous type identifiers.
- Duplicate mappings, aliases, canonicalization, fallback names, suffix handling, and retry state reuse.
- A value resolved once as a literal identifier and later reparsed as a qualified, suffixed, hierarchical, or namespace-bearing identifier.
- Object A supplying a writable name or alias that a later phase resolves as object B.
- Proof accepted before a loop/back-edge, followed by a new lookup after the loop.
- Validation bits saved before object cleanup and merged into the replacement object's state.
- Canonicalization requested by an untrusted client that changes which object supplies authorization data or output identity.
- Length limits, truncation, delimiter placement, escaping, and case folding that make a cross-object name transformation possible for only a subset of target names.
- Signed inner data that is not compared with unsigned outer selectors.
- Directory lookup success treated as proof of possession.
- Strong-binding state inherited from a weaker or different mapping.
- Delegation, impersonation, transition, and protocol-conversion paths where the identity is intentionally changed.
- Secure-channel or local-call options that return authorization data without the validation normally expected by downstream consumers.

For each candidate, state the proposed invariant violation in one sentence before going deeper. Example:

> Input A selects the returned account, while input B supplies the accepted proof, and no later check proves A and B represent the same principal.

Also formulate a state-reuse hypothesis whenever the handler contains a post-verification retry or re-resolution. Example:

> Object A earns validation state, a later transformation resolves object B, and state owned by A is consumed as proof for B without an immutable-identity comparison.

## Completion checklist

Before declaring an authentication area covered, confirm that:

- The top-level state machine covers dispatch through output, including every loop, retry, fallback, back-edge, re-entry, and preserved state.
- Context-specific/legacy element meanings and every security-relevant numeric identifier were checked across request, reply, and compatibility dispatchers; independently accepted identity/proof elements were composed.
- Every mapping/validation flag has its exact source object, immutable owner, epoch, and reviewed copy/merge sites; replacement cannot inherit stale trust.
- Every post-proof normalization, canonicalization, alias, conversion, and lookup was enumerated.
- Every directory/database-derived resolver input passed immutable-ID fixed-point checks; attacker-writable inputs were tested for delimiters, suffixes, aliases, escaping, case folding, and length limits.
- Final resolved, proof, key, authorization, and returned identities are bound; verification, reply, and session keys come from the intended principal.
- Compatibility, fallback, retry, and optional-check paths were included, with a distinct A/B matrix for every identity transformation.
- Partial decompilation and unresolved indirect calls are identified; high-impact static candidates are dynamically validated or explicitly pending.
- Work stayed within the non-goals: no fuzzing, memory-corruption, or crash-only research.
