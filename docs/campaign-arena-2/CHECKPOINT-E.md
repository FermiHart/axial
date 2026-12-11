# Block E checkpoint (W50)

SPDX-License-Identifier: LicenseRef-SPL-1.0

W41–W50 complete in the arena project (Axial surface unchanged this
block except campaign docs):

- Provider adapters (OpenAI-compatible, Anthropic, Google) with
  per-call cost accounting; keys/prices only via env.
- Agent harness: model-proposed code executes in the W31 sandbox,
  deterministic graders judge, feedback loops — systems, not bare
  completions, are measured.
- Live calibration panel stores difficulty from executed attempts.
- Browser flows: live arena shell, creator publish (source text →
  seal + DIST), solver submit by kind, per-attempt replay viewer,
  public rankings with solver detail.
- Closed-beta cut defined and gated (W48: env inventory meta-test,
  compose, BETA.md checklist).

Honest limits: provider calls are proven against fake-fetch and mock
providers in this environment (no live keys here); wiring real keys
is deployment configuration, exercised by the same adapters. The
host remains operator-trusted at the network edge — Block F hardens
deployment, persistence and economy.
