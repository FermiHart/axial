# Campaign ARENA-30 II — from reference host to public beta

SPDX-License-Identifier: LicenseRef-SPL-1.0
Baseline: `main` @ `aca46a7` (ARENA-30 complete, audit gate green).
Same discipline as ARENA-30: one gated wave per commit, STATUS entries,
no ungated merges. Minimum shippable cut: mid-Block E (~W48, closed
beta with real models in sandbox). Full campaign: W31–W60.

Operational rule (2026-12-11): **every wave is committed AND pushed
immediately** — the working host may restart without warning, so no
wave may exist only locally. Verify `HEAD == origin/main` in both
repos before starting a new wave.

Thesis unchanged: the host stays thin muscle; every decision is an
Axial cell. This phase makes the host safe to expose and gives it real
brains and a face.

## Block D — Safe execution of untrusted code (W31–W40)

| Wave | Deliverable |
|---|---|
| W31 | Solver sandbox: Docker backend + unshare-namespace fallback (no network, ro rootfs/challenge, tmpfs work, RW out bind, timeout/prlimit) — DONE |
| W32 | Sandbox hardening: seccomp-ish limits where available, env/locale pinning, output-size and fork-bomb regression tests |
| W33 | Recorder service separation: recorder key custody outside the host process; replay endpoint served from stored episodes only |
| W34 | AuthN/Z: accounts, roles (creator/solver/admin), API keys; `authenticated` fact becomes real |
| W35 | Signed admission loader (v2) wired into host policy loading; revocation checked per duel |
| W36 | Budget enforcement as infrastructure: per-duel/per-solver caps, kill on exceed, ledger of spend |
| W37 | Rate limits + attempt economics (backoff, locked budgets after exhaustion) |
| W38 | Grader isolation: grader runs outside solver sandbox with hash-only flag custody |
| W39 | Adversarial regression suite II: sandbox escape attempts, flag/master leak hunts, replay forgery over HTTP |
| W40 | Block D checkpoint: external review of isolation claims; STATUS audit |

## Block E — Real brains + interface (W41–W50)

| Wave | Deliverable |
|---|---|
| W41 | Provider adapters (OpenAI/Anthropic/Google/open endpoints) behind env keys, cost accounting per call |
| W42 | Agent harness in sandbox: tool loop (read challenge, run commands, submit) as swappable solver systems |
| W43 | Real calibration panel: provider models attempt challenges; difficulty facts from live attempts |
| W44 | Frontend shell: arena live view (duels as they settle) |
| W45 | Creator flow UI: source editor → pipeline preview (check/seal/seal-dist subjects) |
| W46 | Solver flow UI: submit witness/answer/patch with budget meter |
| W47 | Replay viewer: recorded tool-call timeline reconstruction |
| W48 | Closed-beta cut: real models in sandbox behind auth — shippable milestone |
| W49 | Rankings public pages: profiles + Pareto with live data |
| W50 | Block E checkpoint |

## Block F — Public beta (W51–W60)

| Wave | Deliverable |
|---|---|
| W51 | Production persistence: content-addressed artifacts, migrations, backups/restore drill |
| W52 | Deploy: compose (host + recorder + grader), TLS termination guidance, health/readiness |
| W53 | Observability: structured logs, duel metrics, alerting hooks |
| W54 | Economy beta: credits, dynamic bounty curves from calibration, creator/solvers ledger |
| W55 | Season 1 catalog: ≥50 calibrated challenges across types |
| W56 | Anti-cheat operations: canary instances, grader-tamper drills, abuse response runbook |
| W57 | Recorder/grader external audit and published trust statement |
| W58 | Closed→public beta rollout gates (load, abuse, cost ceilings) |
| W59 | Launch: Season 1 public, creator submissions open |
| W60 | Campaign checkpoint report + next-30 backlog from live evidence |

## Explicitly deferred

Language syntax growth (incl. `for`) unless a shipped challenge prices
it; multi-region deployment; token/crypto payments (credits are an
internal ledger only); fully formal math proofs (Lean stays external
grader territory, as in W27).
