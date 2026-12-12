# Campaign ARENA-30 III "Moneyball" — final checkpoint (W80)

SPDX-License-Identifier: LicenseRef-SPL-1.0

Baseline `5d52771` (ARENA-30 II complete) → this checkpoint.
Every wave landed gated, committed and pushed in both repos
(host may restart anytime — nothing lived only locally).

## Sprint 1 — Charge (W61–W65) ✅
Plan catalog with included credits and per-plan solver caps;
paywall moments (private challenges, live-panel size, agent steps)
gated by plan in economy mode; bounty marketplace v1 with escrow
at publish, 85/15 creator/platform settle split, public board and
refund; sponsor seasons paid onto the platform ledger account;
Enterprise Vault accounts with seats and usage export.

## Sprint 2 — Grow (W66–W70) ✅
Shareable SVG replay cards; programmatic SEO pages (challenge +
matchup, seeds never served); bilateral referral credits with
anti-abuse rules; scheduled live events with derived status;
creator quests (first-publish boost, trap-of-the-week computed
from settlements).

## Sprint 3 — Retain with intelligence (W71–W75) ✅
Retention telemetry (events → cohorts), transparent churn-risk
scoring with named factors, adaptive matchmaking into the ~0.6
flow zone, lifecycle save plays (credit/pause/resume/downgrade,
experiment-armed), growth snapshot endpoint.

## Extras (W76–W80) ✅
Dynamic bounty pricing (difficulty × age × scarcity quotes with
escrowed adjustments), teams/leagues from member settlements,
white-label embed widget, enterprise compliance evidence pack,
this final checkpoint.

## Money model (as implemented)
Subscriptions by plan (free/pro/team/enterprise) with included
ledger credits; executed attempts debit solver balances; bounties
escrow at publish and pay 85% creator / 15% platform on settle;
sponsors credit the platform account; enterprise tenants gate
Vault audits. All money movement is append-only ledger entries —
balances are derived, never stored authoritatively.

## Verification at checkpoint
- Axial: gate-fast 71 PASS, gate-dist PASS, gate-arena PASS
  (incl. signed-admission node tests), gate-identity PASS;
  full audit CI on this commit.
- Arena host: 106/106 node tests across lifecycle, sandbox,
  auth, budgets, custody, referrals, events, quests, telemetry,
  churn, recommendations, save plays, growth, pricing, teams,
  embed, compliance, redteam I+II, frontend, deploy, seasons.

## Honest limits entering operation
Live provider keys are deployment config (adapters proven against
fake-fetch and mocks; one real SubQ key exercised the agent harness
end-to-end during the campaign). The unshare sandbox backend is
reference-grade (shared kernel) — production uses Docker. Recorder
separation is a subprocess boundary today. Compose does not
terminate TLS. Laws remain executable cases, not formal proofs.

## Next-campaign seed backlog (from evidence)
Multi-tenancy with org-scoped keys; recorder/grader as separate
hosts; public creator signup + moderation queue; dynamic bounty
curves learned from live settlement data; formal-proof math track
via external checkers; regional deployment. Language syntax grows
only if a shipped challenge prices it.
