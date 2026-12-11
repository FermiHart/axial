# Campaign ARENA-30 — Axial evolves by orchestrating model arenas

SPDX-License-Identifier: LicenseRef-SPL-1.0
Baseline: `main` @ `6bdf7eb` (DIST-COMMIT distribution profile landed).
Rule (same discipline as previous campaigns): every wave lands with its
fixture/test in the same commit, `make gate` green, and a STATUS entry.
A wave that cannot be gated does not merge.

Thesis: an adversarial arena (models/humans create challenges, break them,
patch them; deterministic graders + Axial decision cells settle) is the
practical workload that hardens Axial — every language/toolchain gap the
arena hits becomes a versioned profile with fixtures, never a hack in the
host. The host stays thin muscle (HTTP, queue, DB, sandbox, model APIs);
**all decisions are Axial cells** (`examples/arena/`).

## Block I — Control plane & DIST hardening (W01–W10)

| Wave | Deliverable | Gate |
|---|---|---|
| W01 | Arena control cells landed as gated examples: `admit_challenge`, `grant_duel`, `grade_settle` (portable-decision-v2), `cap_mask`, `duel_budget_fits` (native) | `gate-arena` |
| W02 | Dossier observer understands DIST-COMMIT: parse/verify/report `DIST-COMMIT` with execution `UNOBSERVED`, checked subject unchanged | dossier fixtures + gate-audit |
| W03 | Embed regression: DIST refused under `ADMIT_CHECKED`, admitted as signature-valid only; inspect JSON label locked by test | audit40 embed tests |
| W04 | E1 bitwise profile `arena-mask-v1`: restricted `&`/`~` on u64 with fuel costs, canon + type laws, fixtures | gate-frontend + spec update |
| W05 | `mask_within(mask, allowed)` native validator cell replaces host-computed `capsWithinPolicy` fact | `gate-arena` extended |
| W06 | E2 `axi seal`/`seal-dist` from `.axi` source directly (no compile→dis roundtrip); subject parity fixture vs AXS path | `gate-dist` extended |
| W07 | Signed policy admission v2 for arena policies: signed manifest pins + durable revocation (SQLite pattern from `games-authority-sqlite-v1`) | new loader tests |
| W08 | Recorderdistinctness + replay-match facts produced by a single recorder tool path; arena settle fixtures consume real `.axr` episodes | `gate-arena` extended |
| W09 | Performance wave: measure seal/seal-dist/run on arena cells (fuel + wall), publish evidence under `docs/campaign-arena/evidence/` | bench report, no threshold faked |
| W10 | Block I checkpoint: full `make gate` green, STATUS audit, backlog reprioritized from evidence | checkpoint commit |

## Block II — Arena host MVP, thin by construction (W11–W20)

Host lives in the arena project; Axial pins it by cell `ifaceHash` +
compiler digest. No business rule may exist outside `examples/arena/*.axi`
(review + gate: every new decision path needs a cell and a fixture).

| Wave | Deliverable |
|---|---|
| W11 | Node host scaffold: HTTP, SQLite store, portable-decision-v2 admission loader (games-admission pattern) |
| W12 | Duel runner: ephemeral `axi run`, caps from `cap_mask`, fuel + API-cost accounting per run |
| W13 | Grader facts service: deterministic execution (target + submission), flag compare by hash only |
| W14 | Duel API wiring: challenge publish (`admit_challenge`), duel grant (`grant_duel`), settlement (`grade_settle`) |
| W15 | Replay/dispute endpoint: `axi replay` re-execution as the appeal path |
| W16 | Ranking: per-system profiles (Hunter/Patcher/Creator) + Pareto ($/solve, fuel/solve) |
| W17 | Creator pipeline: source → sealed master → `seal-dist` publication gate inside the host flow |
| W18 | Defender mode: patch submission as a sealed cell; mutation battery produces settle facts |
| W19 | Calibration panel: cheap-model panel estimates difficulty before a challenge can enter `admit_challenge` facts |
| W20 | Block II checkpoint: end-to-end blind duel settles from the host with replay proof; evidence published |

## Block III — Challenge evolution feeding the language (W21–W30)

| Wave | Deliverable |
|---|---|
| W21 | E3 string builtins profile (`str.lower`, `str.len`, `str.slice`) with fuel-table costs and laws |
| W22 | Defender season for `policy_break_001`: the patch that was impossible pre-W21 becomes writable; mutation battery season 1 |
| W23 | E4 bounded iteration over `bytes` (syntax-capped, fuel-priced) profile + fixtures |
| W24 | Fragment challenges v1 (multi-file secret reconstruction) on top of W23 — the "30 files" primitive |
| W25 | E6 seeded numeric instances (portable-numeric profile): fresh crypto instances per duel from recorder-held seed |
| W26 | Crypto-break seed challenges (external targets, facts-graded) |
| W27 | Math duel season 1: structured claims, deterministic checkers; formal-proof track scoped separately |
| W28 | Private vault pilot: authorized-code upload facts, dossier-style report, no ambient authority |
| W29 | Self red-team audit of the arena: grader-tamper, law-confidentiality (DIST) and replay regressions re-proven adversarially |
| W30 | Campaign checkpoint: public status report; next-30 backlog rewritten from measured evidence |

## Out of scope (explicit)

No LLM-as-judge anywhere. No production/safety certification claims
beyond what gates prove. Fuel is not wall-clock. Exploit execution only
against synthetic/authorized targets in isolated sandboxes.
