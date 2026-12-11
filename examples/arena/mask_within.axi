# Arena cap-mask validator (native profile, campaign W05). True iff every
# bit set in mask is also set in allowed — the capsWithinPolicy fact of
# admit_challenge is now decidable by this cell instead of host arithmetic.
cell mask_within : fn(mask: u64, allowed: u64) -> bool
  fuel 1000
  pure
{
  let outside = bits.and(mask, bits.not(allowed))
  ret outside == 0
}
