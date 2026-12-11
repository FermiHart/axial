cell is_secret_name nregs=4
  contract 1
    param name str
    ret bool
    fuel 100
    pure
  endcontract
  k0 u64 0
  k1 str "SECRET"
  k2 str "TOKEN"
  k3 str "KEY"
  k4 str "PASS"
  k5 u64 1
  mov r1 r0
  ldk r2 k1
  eq r3 r1 r2
  jf r3 +4
  ldk r1 k0
  eq r2 r1 r1
  ret r2
  mov r1 r0
  ldk r2 k2
  eq r3 r1 r2
  jf r3 +4
  ldk r1 k0
  eq r2 r1 r1
  ret r2
  mov r1 r0
  ldk r2 k3
  eq r3 r1 r2
  jf r3 +4
  ldk r1 k0
  eq r2 r1 r1
  ret r2
  mov r1 r0
  ldk r2 k4
  eq r3 r1 r2
  jf r3 +4
  ldk r1 k0
  eq r2 r1 r1
  ret r2
  ldk r1 k0
  ldk r2 k5
  eq r3 r1 r2
  ret r3
end

cell grant_export nregs=4
  contract 1
    param name str
    ret bool
    fuel 1000
    pure
  endcontract
  k0 u64 0
  mov r2 r0
  mov r1 r2
  call r1 @is_secret_name 1
  mov r2 r1
  mov r1 r2
  not r3 r1
  ret r3
end

cell law_direct_block_works nregs=2
  contract 1
    ret bool
    fuel 1000
    pure
  endcontract
  k0 u64 0
  k1 str "SECRET"
  ldk r1 k1
  mov r0 r1
  call r0 @is_secret_name 1
  mov r1 r0
  mov r0 r1
  ret r0
end

cell law_case_bypass_exists nregs=2
  contract 1
    ret bool
    fuel 1000
    pure
  endcontract
  k0 u64 0
  k1 str "secret"
  ldk r1 k1
  mov r0 r1
  call r0 @grant_export 1
  mov r1 r0
  mov r0 r1
  ret r0
end
