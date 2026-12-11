cell sum_from : fn(data: bytes, i: u64) -> u64
  fuel 100_000
  pure
{
  let n = blob.len(data)
  if i >= n { ret 0 }
  let b = blob.get(data, i)
  let rest = sum_from(data, i + 1)
  ret b + rest
}

cell bytes_valid : fn(data: bytes) -> u64
  fuel 100_000
  pure
{
  ret sum_from(data, 0)
}
