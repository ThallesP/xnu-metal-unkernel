(module
 (import "env" "yield" (func $yield (param i64) (result i64)))
 (memory $m i64 1)
 (func (export "run") (param $id i64) (param $mode i32) (result i64)
  (drop (call $yield (local.get $id)))
  (if (i32.eq (local.get $mode) (i32.const 1)) (then unreachable))
  (i64.const 7)))
