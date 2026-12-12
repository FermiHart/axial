# Campaign ARENA-30 IV "Scale & Trust" — final checkpoint (W90)

SPDX-License-Identifier: LicenseRef-SPL-1.0

Baseline `31c0565` (ARENA-30 II + III complete) → this checkpoint.
Executed in automode: every wave gated, committed and pushed in
both repos immediately (host may restart anytime).

## W81–W85 — scale foundations ✅
Multi-tenancy registry/memberships with tenant-tagged challenges;
recorder/grader daemon separation (JSON-lines loop services +
configurable daemon commands); public creator signup with
moderation queue and custodied issued keys (hashed at rest,
revocable); challenge reports with hide enforcement; learned
bounty curves (median implied base from settlements feeds quotes).

## W86–W90 — trust & operation ✅
Bounded proof certificates for the math track (fuel-stepped
evaluator, structural binding to the claim); regional deployment
shape (region identity, federation summary, isolated compose
instance); tenant enforcement on duel creation; public status
surface; this checkpoint.

## Verification at checkpoint
- Arena host: full node suite green (see STATUS evidence).
- Axial: gate-fast, gate-dist, gate-arena, gate-identity green
  locally; full audit CI on this commit.

## Honest limits entering operation
Live provider keys remain deployment config (SubQ exercised live
during the campaign; NVIDIA adapter ready, key not yet present).
Recorder/grader daemons are subprocess boundaries in this
environment — separate hosts are a deployment choice via the
daemon-command configuration, not yet a shipped topology. The
unshare sandbox backend remains dev-grade; production is Docker.
State stays region-local; federation is summaries, not replication.

## Next-campaign seed backlog
Org-scoped API keys end-to-end (tenant keys, not just memberships);
separate recorder/grader containers in compose; public creator
signup with moderation SLA + appeals; bounty curves learned from
live volume; proof track v2 (equational step certificates);
cross-region ranking aggregation service.
