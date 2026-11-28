// The AArch64 system registers XNU's (reused) arm code reads and writes,
// modelled for one wasm CPU. Shared by the Node runner and the browser host.
// __builtin_arm_rsr/wsr(name) become xnu_host.rsr64/wsr64 calls with the
// register's name (port/include/wasm_compat.h).
export function makeSysregs({ now24MHz, trace = false } = {}) {
  const regs = new Map(Object.entries({
    // Apple implementer (0x61), an M1-class part; XNU reads it to pick CPU
    // family quirks (osfmk/arm/cpuid.c)
    MIDR_EL1: 0x611f0220n,
    MPIDR_EL1: 0x80000000n,     // uniprocessor, aff0 = 0
    CNTFRQ_EL0: 24000000n,
    DAIF: 0x3c0n,               // D, A, I, F masked at reset
    CurrentEL: 1n << 2n,        // EL1
    SPSel: 1n,
    ID_AA64ISAR0_EL1: 0n,
    ID_AA64ISAR1_EL1: 0n,
    ID_AA64PFR0_EL1: 0x11n,     // EL0/EL1 AArch64 only
    ID_AA64MMFR0_EL1: 0x5n,     // 48-bit PA
    CTR_EL0: 0x8444c004n,       // 64-byte lines (DminLine/IminLine = 4)
    DCZID_EL0: 0x4n,            // DC ZVA 64 bytes
    CLIDR_EL1: 0x0a200023n,     // L1 split I/D, L2 unified
    CCSIDR_EL1: 0xfe03an,       // 64 KiB, 8-way, 64-byte lines (whatever CSSELR says)
  }));
  const seen = new Set();
  const counter = () => BigInt(Math.floor(now24MHz()));
  return {
    regs,
    read(name) {
      switch (name) {
        case 'CNTVCT_EL0': case 'CNTPCT_EL0': case 'CNTVCTSS_EL0': case 'CNTPCTSS_EL0':
          return counter();
      }
      if (!regs.has(name)) {
        if (trace && !seen.has(name)) { seen.add(name); console.log(`[sysreg] read of unmodelled ${name} -> 0`); }
        return 0n;
      }
      return regs.get(name);
    },
    write(name, v) {
      v = BigInt.asUintN(64, BigInt(v));
      switch (name) {
        // MSR DAIFSet/DAIFClr, #imm: the immediate is the DAIF nibble
        case 'DAIFSet': regs.set('DAIF', regs.get('DAIF') | ((v & 0xfn) << 6n)); return;
        case 'DAIFClr': regs.set('DAIF', regs.get('DAIF') & ~((v & 0xfn) << 6n)); return;
      }
      if (trace && !regs.has(name) && !seen.has(name)) { seen.add(name); console.log(`[sysreg] write of unmodelled ${name} = 0x${v.toString(16)}`); }
      regs.set(name, v);
    },
  };
}
