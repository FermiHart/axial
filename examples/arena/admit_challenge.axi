# Arena control plane: challenge admission (portable-decision-v2 shape).
# Host supplies authoritative boolean facts; this cell is the only admission rule.
# First failing check determines the typed err reason (order is the policy).
cell decide : fn(authenticated: bool, exists: bool, signatureValid: bool, lawsGreen: bool, capsWithinPolicy: bool, fuelWithinBudget: bool, freshInstance: bool, recorderReady: bool) -> ok | err.IdentityUnknown | err.NotFound | err.SignatureInvalid | err.LawsRed | err.CapsExcessive | err.FuelExcessive | err.StaleInstance | err.RecorderUnavailable
  fuel 64
  pure
{
  if !authenticated { ret err.IdentityUnknown }
  if !exists { ret err.NotFound }
  if !signatureValid { ret err.SignatureInvalid }
  if !lawsGreen { ret err.LawsRed }
  if !capsWithinPolicy { ret err.CapsExcessive }
  if !fuelWithinBudget { ret err.FuelExcessive }
  if !freshInstance { ret err.StaleInstance }
  if !recorderReady { ret err.RecorderUnavailable }
  ret ok
}
