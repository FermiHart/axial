# Campaign ARENA-30 III — Moneyball: revenue, growth loops, retention

SPDX-License-Identifier: LicenseRef-SPL-1.0
Baseline: ARENA-30 II complete (`main` @ `5d52771`, audit green).
Operational rule inherited: **every wave committed AND pushed
immediately in both repos** (working host may restart anytime).
No wave merges without a gate and a metric it moves.

Monetization thesis: free tier feeds the arena; paid tiers sell
privacy, volume and speed; the marketplace takes 15% of bounties;
sponsors pay for leaderboard position; Enterprise Vault is the
annual contract. Retention is an algorithmic system (telemetry →
churn score → save plays → measured), never dark patterns.

## Sprint 1 — Charge (W61–W65)
- W61 Pricing & live credits: plan catalog, plan assignment with
  included credits, plan-based solver caps
- W62 Paywall moments: private challenges, live-panel size,
  agent steps — gated by plan at the exact moment of value
- W63 Bounty marketplace v1: escrow at publish, 15% platform take,
  public bounty board, refund on cancel
- W64 Sponsor seasons: paid sponsor slots on season surface
- W65 Enterprise Vault checkout: accounts/seats, usage export

## Sprint 2 — Grow (W66–W70)
- W66 Shareable replay cards (SVG OG per duel)
- W67 Programmatic SEO: challenge + matchup pages
- W68 Referral credits (both-sided, anti-fraud caps)
- W69 Live events: scheduled title matches with countdowns
- W70 Creator quests: first-publish boost, trap-of-the-week

## Sprint 3 — Retain with intelligence (W71–W75)
- W71 Retention telemetry pipeline + cohort snapshots
- W72 Churn-risk engine v1 (transparent rules → score/segment)
- W73 Adaptive matchmaking (next challenge at ~60% predicted solve)
- W74 Lifecycle save plays (credit/pause/downgrade, A/B bucketed)
- W75 Growth checkpoint (LTV/CAC proxies, experiment results)

## Extras (W76–W80)
- W76 Dynamic bounty pricing engine (difficulty/age/supply quotes)
- W77 Teams & leagues (standings from member settles)
- W78 White-label embed widget for duels
- W79 Enterprise compliance evidence pack
- W80 Final checkpoint report + next-campaign backlog

## Brand system
Obsidian `#070B12` base, volt lime `#A3E635` action/win, signal red
`#FF4D5E` loss, ice blue `#38BDF8` system/trust, gold `#F5C451`
money/bounty only. Color is never the only signal (label + icon).
