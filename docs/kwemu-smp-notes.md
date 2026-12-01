# kwemu on several CPUs: state, 2026-12-01 11:15

Written by the emulator agent so that the work can go on without it. Measured = run; read = from the code only.

## Objects (work/kwemu-smp, README there)
- 0022 (9001ce91...): in use. Measured: tears LDP/STP X, W and Q pairs between CPUs (test/smp, 9 of 9 tests), so SMP passes on it are provisional.
- 0023 first version (c1c88617, clone work/kwemu-jit commit ab30b53, not in patches/): WITHDRAWN. On the SMP kernel (k3), 4 CPUs, dyld aborts ("cpu type/subtype
  in slice (x86_64) does not match fat header (unknown)") in 4 of 5 boots, 47-49 crashes; 0022 none in 4 boots; 0023 on 1 CPU none (SMP agent's numbers).
- the -counts object has the same source: discard its counts.

## 0023: cause unknown
What 0023 changed against 0022: (a) the atomics build has the simd128 feature, so LLVM vectorises much of kwemu (decoder, translate, runOps), not only the pairs;
(b) hostLoad/hostStore volatile, u128 as one v128; (c) JIT: LDP/STP X as v128, W as i64; (d) interpreter pairs, LDR/STR Q, LDXP.
Read and excluded: different kwemu.wasm / kwemu-cpu.wasm (same code now); stack (kmem_alloc, 256 KiB, page aligned); kw_regs (16-aligned); kw_cpu (page aligned);
probe flags (set by CPU 0 first, skipped by the others); host capabilities (same code). Nothing found in the diff that depends on the CPU.
Side finding (read): a module with an LDP now declares some 110 locals (l_q lies behind the V registers): slow entry in Liftoff; to change.
Next, in this order: (1) test/smp must start further CPUs as the kernel does (data-less instance, kw_cpu_init after CPU 0 has run guest code, threads that move
between CPUs) and FAIL with c1c88617; (2) bisect with three objects: A = simd128 flag only, B = JIT pairs only (c), C = interpreter only (b, d), on the kernel;
(3) fix; unit tests, checker to its end, Chromium Workers; (4) at least 20 kernel boots with 4 CPUs and 0 aborts, the same number on 0022.

## Written, unbuilt (clone branches)
- pair 566c619: 16-byte CASP/STXP as one load and one store under the lock (a write into the pair by anything else in between is lost), litmus tests for it.
- ring a94f638 (0025): IC IVAU ring by host page, ISB as a barrier. Count first whether IC IVAU is what makes 2 CPUs slow (no valid counts yet).
- large2 (0024): large range flushes, TLB oracle; its tests were weak, two mutants (L4, W1) not caught when last run.
## Measured
- M5: no torn access inside a 64-byte block (10^7 to 10^8 reads a case); across 64 bytes torn; 32-byte LDP Q torn between its halves only.
- V8 gives a second Worker the finished code of a byte-identical module (first call 0.02 against 1.17 ms Node 24, 0.35 ms Chromium 159): the basis of the shared
  registry (design agreed: kw_set_shared(cpu, area, bytes), 16 MiB from the kernel, no long waits; nothing written).
- Full flush every 437,000 instructions costs 7 % (25 functions) and 25 % (400), Chromium, one CPU.
## Open
bi-d16's checker stop (0022 names its checks); 0022's Chromium cost; CASP against other writers of the same 16 bytes: which Apple code could mix them is not looked at.
