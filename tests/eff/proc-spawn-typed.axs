.eff proc.Spawn

cell child nregs=2
  contract 1
    param x u64
    ret u64
    fuel 1000
    pure
  endcontract
  k0 u64 1
  ldk r1 k0
  add r0 r0 r1
  ret r0
end

cell main nregs=3
  contract 1
    ret u64
    cap proc.Spawn
    fuel 100000
  endcontract
  k0 str "AXS2\0child\00\01\010000000000000029\0"
  k1 str "1000000000000002a\0"
  k2 u64 1
  k3 u64 0
  ldk r0 k0
  eff r1 @proc.Spawn r0
  ldk r0 k1
  eq r2 r1 r0
  jf r2 +3
  ldk r0 k2
  ret r0
  ldk r0 k3
  ret r0
end
