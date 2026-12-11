# Campaign ARENA-30 — checkpoint report (W30)

SPDX-License-Identifier: LicenseRef-SPL-1.0

Baseline `6bdf7eb` (DIST-COMMIT) → HEAD of this checkpoint. Every wave
landed with a gate in the same commit; the full audit gate is the
block-level arbiter.

## Block I — control plane & DIST hardening (W01–W10) ✅

Arena decision cells as gated examples (`examples/arena/`, `gate-arena`);
dossier observer reads DIST-COMMIT (`UNOBSERVED`, redacted names);
embed regression locks DIST ≠ CHECKED; `bits.*` profile + `mask_within`
validator cell; `seal`/`seal-dist` accept `.axi` source with subject
parity; signed policy admission v2 with durable revocation; settle
facts from real recorder episodes; performance evidence
(`evidence/W09.md`).

## Block II — thin arena host (W11–W20) ✅

Reference Node host in the arena project: no policy logic outside Axial
cells. Scaffold → native runner with `cap_mask` grants + fuel
accounting → deterministic grader facts → duel API (admit/grant/submit
through cells) → replay verification + dispute endpoint → rankings with
Pareto frontier → creator pipeline (seal/seal-dist) → defender battery →
calibration by execution → isolated end-to-end lifecycle test.

## Block III — evolution by challenge (W21–W30) ✅

- `text.len/lower/slice/find/rfind` + `math.to_u64` builtins (W21/W22);
  defender patch canonicalizes (lower → basename → stem) instead of
  enumerating spellings.
- `blob.len/get/slice` + fuel-bounded recursion profile (W23,
  `docs/BOUNDED-ITERATION-V1.md`).
- Fragment challenges (W24), seeded LCG + repeating-key XOR crypto
  (W25/W26), witness-checked math duels (W27), authorized vault pilot
  (W28), self red-team audit (W29), this checkpoint (W30).

## Scoped deviations (honest)

- W04 delivered bitwise ops as **builtins** (`bits.*`), not new syntax:
  the registry is the documented extension point and avoids opcode/ABI
  renumbering. Syntax ops remain a possible future profile.
- W23 delivered bounded iteration as **recursion + blob builtins +
  fuel**, no `for` syntax; the 256 call-depth chunking limit is
  documented in the profile.
- The host is a **local reference implementation**: operator-local
  trust, no untrusted-code sandbox yet. Production boundaries are
  stated in its README and `SELF-REDTEAM.md` (arena project).

## Verification at checkpoint

Local: `gate-fast` 71 PASS, `gate-dist` PASS, `gate-arena` PASS
(incl. signed-admission node tests), host `npm test` 16/16.
Remote: Axial audit gate on this commit (see STATUS.json evidence).

## Next 30 (seed backlog, from evidence)

Real model-provider panels feeding calibration; sandbox isolation for
untrusted solver code (Docker per duel); signed admission for host
policies in production custody; `for`-syntax only if a workload prices
it; formal-proof math track (Lean checker as external grader facts);
multi-instance fragment/calibration economics (dynamic bounty curves).
