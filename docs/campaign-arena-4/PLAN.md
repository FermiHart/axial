# Campaign ARENA-30 IV — Scale & Trust (W81–W90)

SPDX-License-Identifier: LicenseRef-SPL-1.0
Baseline: ARENA-30 II + III complete (`main` @ `31c0565`, audit green;
arena host 106/106). Executed in automode by operator instruction:
every wave gated, committed and pushed immediately in both repos
(working host may restart anytime — verify `HEAD == origin/main`
before each wave).

## Waves
- W81 Multi-tenancy: tenant registry, memberships, tenant-tagged
  challenges, tenant-filtered challenge list
- W82 Recorder/grader daemon separation: loop-protocol subprocess
  services (batch JSON-lines), tested multi-request per process
- W83 Public creator signup + moderation queue: pending accounts,
  admin approval issues custodied API keys (hashed at rest)
- W84 Challenge reports + hide enforcement on duel creation
- W85 Dynamic bounty curves learned from settlement history
  (median implied base → suggested pricing factor)
- W86 Formal-proof math track: bounded proof certificates checked
  by a fuel-stepped host evaluator (new math subtype)
- W87 Regional deployment shape: region identity in probes,
  federation summary endpoint, compose region override
- W88 Tenant enforcement on duels (membership must match challenge
  tenant for non-default tenants)
- W89 Public status surface: `/status` + status page from live counts
- W90 Final checkpoint report + next backlog

## Explicit non-goals
No language syntax changes unless a wave prices one. No dark
patterns. No fabricated metrics: every number served is derived
from store facts at request time.
