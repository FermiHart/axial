# Campaign ARENA-30 II — checkpoint report (W60)

SPDX-License-Identifier: LicenseRef-SPL-1.0

Baseline `aca46a7` (ARENA-30 complete) → this checkpoint. The host
lives in the private `axial-arena` repo; Axial carries the campaign
record and the language surface. Every wave landed gated, committed
and pushed (host restarts lose nothing).

## Block D — safe execution (W31–W40) ✅

Solver sandbox (Docker preferred, unshare-pivot fallback with ro
rootfs binds proven by test), recorder-service separation, API-key
auth with roles, signed policy admission wired into cell loading,
budget ledger enforcement, token-bucket rate limits + duel lockout,
isolated grader worker with hash-only persisted custody, adversarial
suite II (caught a RW /usr bind and a socket-destroying 413 bug —
both fixed same-wave).

## Block E — real brains + interface (W41–W50) ✅

Provider adapters with per-call cost accounting (proven against
fake-fetch and mock providers; live keys are deployment config),
sandboxed agent harness with grader feedback, live calibration
panel, and the full browser surface: live arena, creator publish,
solver flow, per-attempt replay viewer, public rankings, closed-beta
cut artifacts (env inventory meta-test, compose, BETA checklist).

## Block F — public beta (W51–W60) ✅

Production persistence (schema v2 migration, content-addressed
artifacts, checksum-verified backup/restore), deploy readiness and
preflight, structured logging + admin metrics, economy beta
(credits gate execution, settled duels pay creator bounties),
Season 1 catalog (50 deterministic challenges), anti-cheat ops
(canaries + runbook), trust evidence pack with one-command
verification, executable rollout gates, Season 1 launch surface
(sanitized catalog endpoint + page), this checkpoint.

## Verification at checkpoint

- Axial: `gate-fast` 71 PASS, `gate-dist`/`gate-arena` PASS,
  `gate-identity` PASS; full audit CI on this commit.
- Arena host: 78/78 node tests (lifecycle, sandbox, auth, budgets,
  custody, redteam I+II, frontend, deploy, observability, economy,
  season catalog, ops, trust, rollout).

## Honest limits entering operation

- Live provider keys were not exercised in the build environment;
  adapters are wire-proven against fakes and mocks.
- The unshare sandbox backend is reference-grade (shared kernel);
  production must use Docker. Compose does not terminate TLS.
- Recorder separation is a subprocess boundary today; a separately
  custodied recorder host remains future work.
- Laws are executable checks over stated cases, not formal proofs;
  DIST commitments are hashes (offline guessing of low-entropy laws
  remains possible in principle — see docs/DIST-SEAL-V1.md).

## Backlog seed (next campaign)

Multi-tenancy with org-scoped keys; separate recorder/grader hosts;
public creator signup with moderation; dynamic bounty curves from
live calibration; formal-proof math track via external checkers;
regional deployment. Language syntax growth only if a shipped
challenge prices it.
