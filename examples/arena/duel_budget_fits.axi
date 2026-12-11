# Duel budget gate, native profile: uses the shipped budget.fits_product
# builtin (overflow-safe product fit). estimated total = est_fuel * attempts.
cell duel_budget_fits : fn(est_fuel: u64, attempts: u64, cap_total: u64) -> bool
  fuel 1000
  pure
{
  let fits = budget.fits_product(est_fuel, attempts, cap_total)
  ret fits
}
