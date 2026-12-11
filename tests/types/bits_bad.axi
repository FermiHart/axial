cell bits_bad : fn(a: bool) -> u64
  fuel 1000
  pure
{
  let x = bits.and(a, 1)
  ret x
}
