cell text_probe : fn(s: str) -> bool
  fuel 10_000
  pure
{
  let l = text.lower(s)
  if l != "abc" { ret false }
  let sl = text.slice(s, 1, 2)
  if sl != "bC" { ret false }
  let idx = text.find(s, "C")
  let two = idx + -2
  if two != -0 { ret false }
  let last = text.rfind(s, "b")
  let lu = math.to_u64(last)
  if lu != 1 { ret false }
  let missing = text.find(s, "z")
  ret missing < -0
}
