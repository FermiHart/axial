# Arena cap-mask v1 (native profile). Mode -> cap bits for axi-runner cells.
# bit0=1 fs.Read | bit1=2 fs.Write | bit2=4 crypto.Hash | bit3=8 io.Write
# bit4=16 net.Connect. Unknown mode = 0 (deny by default).
# Host translates a granted mask to explicit --cap flags; any bit outside
# the pinned mask table makes capsWithinPolicy false in admit_challenge.
cell cap_mask : fn(mode: u64) -> u64
  fuel 1000
  pure
{
  if mode == 0 { ret 1 }
  if mode == 1 { ret 1 }
  if mode == 2 { ret 3 }
  if mode == 3 { ret 5 }
  ret 0
}
