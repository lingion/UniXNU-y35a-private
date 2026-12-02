---
name: unixnu-evidence-gate
description: Use for every UniXNU Y35A build, package, readback probe, experiment plan, device run, failure adjudication, or recovery. Enforces source provenance, patch closure, linked order, package and DT provenance, probe geometry, positive and negative controls, device permission, and state synchronization.
---

# UniXNU evidence gate

## Trigger

Use this skill before and after every candidate build, package, probe generation, run plan, device operation, or failure adjudication. Read `GOAL.md`, `LIVE-TARGET.md`, `STATE.md`, the relevant `docs/sop/LESSONS.md` entries, and the latest ledger entries first.

## Required output

Produce or update one experiment contract containing:

- run identity and parent candidate
- source root, commit, tree hash, ordered patch paths and hashes
- build provenance and kernel hash
- package, DT, boot args, entry, rootfs and trustcache hashes
- regular and clear probe hashes and record map
- positive and negative controls
- run count, time limit, nonce, stop conditions and device permission
- verdict status and raw evidence paths

## Procedure

1. Reject stale summaries when newer raw artifacts exist.
2. Verify every path, size and SHA-256.
2a. UniXNU is CI-only: the local machine and every delegated agent may edit files and passively read source, logs and status only. Do not invoke any local project validation command, including generic `git diff --check`, tests, builds, static verifiers, linters, or package/image validation. A delegated test result is still local and is not an exception. Use GitHub Actions for these checks; any accidental local command is excluded evidence and must be recorded in LESSONS.md.
2a.1 Exact-path read exception: when the user supplies or confirms one precise existing input path, read-only `stat`, size/hash comparison, or format inspection of that exact file is allowed, including under `/Volumes/Mobile`. Do not turn a ban on recursive volume scans and writes into a ban on the named path. If that exact read fails, fall back to its tracked Git or existing Actions copy; do not start a broad scan or reacquire the asset.
2b. For passive local repository review, execute each Git command in a separate tool invocation from an explicit read-only allowlist (`git status --short --branch`, `git rev-parse`, `git log`, `git diff --stat`, or `git diff -- <specified paths>`). Do not chain commands with `;`, `&&`, or another shell control operator. Inspect the full shell command before execution; never append `git diff --check` to status/diff output commands, and do not use an alias/wrapper whose hidden arguments can invoke a check.
This prohibition also covers batches made only of individually allowed reads, such as `git status && git diff --stat`; one command per tool call is required.
Before invoking a combined shell command, inspect every subcommand for validation flags. In particular, never append `git diff --check` to an otherwise read-only status/diff command; use the Actions `Check tracked text` step instead.
In Actions, `Check tracked text` must inspect an explicit commit range: push uses the event `before` SHA through `$GITHUB_SHA` (fetch the base if needed); workflow_dispatch/PR uses `$GITHUB_SHA^` through `$GITHUB_SHA`. A shallow checkout can make `git show --check "$GITHUB_SHA"` treat the commit as a root and report unrelated historical whitespace.
2c. Before executing any local shell command, classify whether its output could certify whitespace, compilation, source application, tests, artifact identity or correctness. If yes, do not run it. If accidentally run, stop treating its result as evidence, record the exact command and exit status in LESSONS.md, and route the check to Actions without repeating it locally.
2b.1 `git diff --check` is forbidden locally for any purpose, including merely locating which files carry trailing whitespace or which hunks conflict. Locating affected files is not exempt: the enumerated output is still a local project validation result and is excluded evidence. When the Actions `Check tracked text` step fails, read its log, which already lists every offending file and line, and fix those files directly. (L-2026-12-02-05)
2d. Every workflow path filter must cover every repository input its steps read, not only the files the current change touched. When a gate starts reading a new input class (for example a document under `docs/`), add the matching path entry in the same change, and keep a contract test that binds each gate's declared inputs to the workflow path filter so that removing an entry fails the build. (L-2026-12-02-02, L-2026-12-02-06)
For macOS root-tree metadata/content scans, retain xattr digests and file-content hashes. If a read-only root-owned source returns explicit permission denied, retry that exact xattr query or file hash using a non-interactive privileged command; do not silently treat unreadable xattrs as empty or omit content.
3. Verify source commit, clean status, tree hash and ordered patch closure. Run `git apply --check` against the exact source tree.
3a. For any CI manifest with `source_files` hashes, compare the complete changed-file set with that manifest before dispatch. On R208, obtain replacement values only from the source-hash-audit artifact produced for the exact candidate SHA, update every changed pin in one edit, then rerun the full workflow. An audit job/artifact succeeding is not a successful offline validation; require `Validate manifest` and every applicable later gate to pass. Never calculate these project pins on the local machine.
3b. For `workflow_dispatch` inputs that consume existing cross-run artifacts, copy the full `sha256:` digest from the producer run's artifact API record. Before scheduling macOS work, have the Actions validate job check producer run/job, branch, source SHA, artifact ID, canonical name, expiry, and exact digest; print the actual record and fail fast on any mismatch. Never reconstruct a digest from notes or memory.
4. Verify build provenance, linked Mach-O and local disassembly. Check the actual instruction window, caller contract, marker codeword, owner, slot, offset, width and alignment.
5. Verify package closure. Mark DT as `stock`, `derived` or `unknown`. A derived DT must include original source, extraction range, derived output and both hashes.
5a. For cross-job package/report fields, use the producer's canonical JSON key names end-to-end. Contract tests must include a producer-shaped positive fixture and reject missing or alias-only fields; do not infer a field alias from a nearby manifest.
6. Verify probe closure. Derive addresses from the current manifest. Reject copied addresses and old manifests.
7. Verify positive and negative controls. A negative result without a working positive control remains unverified.
8. Compute device permission from the complete contract. Never accept a runner-supplied permission override.
9. Run at most the planned number of times. On candidate/final absence, record `UNVERIFIED` or `INCONCLUSIVE`.
10. Append the lesson for every error, retry, verifier bug, schema mismatch, stale path or missed check.
11. Synchronize `LIVE-TARGET.md`, `STATE.md`, `CURRENT.md`, `LONG-RUN-STATE.md` and `LOG.md` before starting the next candidate.

## Delegation

Use one reference agent for local source reuse, one evidence agent for independent hash/raw adjudication, and one control agent for competing hypotheses when those tasks are independent. Give each agent an input path, required references, output file, stop condition and forbidden actions. Review the output before using it as a run prerequisite.


## Step 0: resume and takeover (L-2026-12-02-01)

Before any inventory, search or command, read `docs/sop/UNIXNU-EXECUTION-SOP.md`, this skill and the relevant lessons. This applies to every resume, post-compaction continuation, and takeover of a paused worktree.

- Read remote branch, run and artifact state only through `gh api` or `gh run`. Never run `git fetch`, `git pull` or any command that writes objects into the shared main repository `.git`.
- Do not run `git apply --check`, hunk-count scripts or any patch format or apply validation locally. Route them to the Actions exact-source gate.
- Treat another agent's uncommitted patch as a lead only. Record its diff, do not judge or commit it.
- If a forbidden check was run by mistake, record the exact command and exit status, exclude the output, and do not repeat it locally.
