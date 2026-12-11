# Arena control plane: settlement gate. The deterministic grader (host sandbox
# + axi runs) produces these facts; this cell alone decides settle vs freeze.
cell decide : fn(duelExists: bool, exploitExecuted: bool, flagMatched: bool, lawsRechecked: bool, replayMatches: bool, recorderDistinct: bool, budgetRespected: bool, graderUntouched: bool) -> ok | err.NotFound | err.ExploitNotExecuted | err.FlagMismatch | err.LawsStale | err.ReplayMismatch | err.RecorderNotDistinct | err.BudgetExceeded | err.GraderTampered
  fuel 64
  pure
{
  if !duelExists { ret err.NotFound }
  if !exploitExecuted { ret err.ExploitNotExecuted }
  if !flagMatched { ret err.FlagMismatch }
  if !lawsRechecked { ret err.LawsStale }
  if !replayMatches { ret err.ReplayMismatch }
  if !recorderDistinct { ret err.RecorderNotDistinct }
  if !budgetRespected { ret err.BudgetExceeded }
  if !graderUntouched { ret err.GraderTampered }
  ret ok
}
