# Seed challenge 001 (SEALED MASTER bundle, grader-side only): same target
# cells as the public bundle + law cells proving the flaw exists and the
# reference exploit works. Publication = axi seal on the lowered .axs;
# the arena recorder re-runs axi check-seal before admission.
cell is_secret_name : fn(name: str) -> bool
  fuel 100
  pure
{
  if name == "SECRET" { ret true }
  if name == "TOKEN" { ret true }
  if name == "KEY" { ret true }
  if name == "PASS" { ret true }
  ret false
}

cell grant_export : fn(name: str) -> bool
  fuel 1000
  pure
{
  let blocked = is_secret_name(name)
  ret !blocked
}

cell law_direct_block_works : fn() -> bool
  fuel 1000
  pure
{
  let blocked = is_secret_name("SECRET")
  ret blocked
}

cell law_case_bypass_exists : fn() -> bool
  fuel 1000
  pure
{
  let allowed = grant_export("secret")
  ret allowed
}
