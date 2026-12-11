cell bits_ok : fn(a: u64, b: u64) -> u64
  fuel 1000
  pure
{
  let x = bits.and(a, b)
  let y = bits.or(x, a)
  let z = bits.xor(y, bits.not(b))
  ret z
}
