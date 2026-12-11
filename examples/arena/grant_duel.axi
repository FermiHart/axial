# Arena control plane: may a duel run at all? Grants are issued only on ok.
# The pinned cap-mask table (cells/cap_mask.axi) says WHICH caps; this cell
# says WHETHER granting is allowed right now.
cell decide : fn(duelExists: bool, participantsAdmitted: bool, sandboxReady: bool, isolationVerified: bool, budgetFits: bool, recorderArmed: bool) -> ok | err.NotFound | err.ParticipantNotAdmitted | err.SandboxUnavailable | err.IsolationUnverified | err.BudgetExceeded | err.RecorderUnarmed
  fuel 64
  pure
{
  if !duelExists { ret err.NotFound }
  if !participantsAdmitted { ret err.ParticipantNotAdmitted }
  if !sandboxReady { ret err.SandboxUnavailable }
  if !isolationVerified { ret err.IsolationUnverified }
  if !budgetFits { ret err.BudgetExceeded }
  if !recorderArmed { ret err.RecorderUnarmed }
  ret ok
}
