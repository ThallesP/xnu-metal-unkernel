# Hypervisor.framework on xnu-wasm (plan)

Goal: Hypervisor.framework, Virtualization.framework and what is built on them
(Docker Desktop, colima/lima with `vmType: vz`, UTM's Apple backend, Tart) run
unmodified in the guest. Until then, containers run on QEMU's software CPU
(TCG; tests/macos/... and agent-log: works, slowly).

## How Hypervisor.framework talks to the kernel (Apple silicon, macOS 26)

Everything goes through one Mach trap: `hv_trap(index, arg)` = `mov x16, #-5;
svc #0x80` (Hypervisor`hv_trap). XNU's open sources only have the registry
for it (osfmk/kern/hv_support_kext.{c,h}: `hv_set_traps(HV_TASK_TRAP |
HV_THREAD_TRAP, table, count)`, `hv_set_callbacks` for dispatch / preempt /
suspend / thread and task destroy, `kern.hv_support` = `hv_support_available`).
The arm64 implementation behind it is closed (in Apple's kernel, not in
xnu's tarballs). So the work is: implement that trap table in our kernel.

Trap indices, from the call sites in Hypervisor.framework (`mov w0, #N; bl
hv_trap`, disassembled on this Mac):

| index | callers | meaning (inferred) |
|---|---|---|
| 0x0 | `HypervisorCapabilities::get_capabilities`, paravirtualized nested calls | query capabilities (feature registers, IPA size, limits) |
| 0x1 | `Hv::Vm::create` | create the task's VM (stage-2 root) |
| 0x2 | `Hv::Vm::destroy` | destroy it |
| 0x3 | `Hv::Vm::map_space` | `hv_vm_map`: map host VA range -> guest IPA (stage 2) |
| 0x4 | `unmap_space`, `reset_nested_space`, nested map/unmap | `hv_vm_unmap` |
| 0x5 | `protect_space` | `hv_vm_protect` |
| 0x6 / 0x7 | `Hv::Vcpu::create` / `destroy` | vCPU create (thread-bound) / destroy |
| 0x8 | `get/set_system_register`, `VcpuStateManager` accessors | sync vCPU system registers not kept in the shared state page |
| 0x9 | `Hv::Vcpu::run` | `hv_vcpu_run`: enter the guest until an exit |
| 0xa | `hv_vcpus_exit`, `Hv::Vcpu::interrupt` | force running vCPUs out |
| 0xb | `Hv::Vcpu::set_vm_space` | attach a vCPU to an address space |
| 0xc | `create_space`, `create_host_space`, `create_nested_space` | additional stage-2 spaces (hv_vm_space_create) |
| 0xe | `stage1_tlb_operation` | guest stage-1 TLB maintenance on behalf of the VMM |
| 0xf | `Hv::Vcpu::set_sme_state` | SME state |

Still to read out of the framework before implementing (all user-space, can
be done on this Mac with lldb, as above): each trap's argument structure; the
vCPU's shared state page (registers, exit reason/syndrome: `hv_vcpu_exit_t`
from `hv_vcpu_create`) and who maps it; the vGIC (`hv_gic_*`: Hypervisor
emulates the distributor/redistributor in user space on macOS 15+ or asks
the kernel; check which traps hv_gic_create uses); timers (`hv_vcpu_get/
set_vtimer_*`, the vtimer-activated exit).

## The kernel side here

- `hv_set_traps` at boot with our own table (port/osfmk-wasm/wasm_hv.c);
  `hv_support_available = 1` so `kern.hv_support` says yes (the framework and
  Virtualization check it).
- VM = a guest physical address space: a stage-2 map from IPA to the host
  task's pages (`hv_vm_map(uva, ipa, size, flags)` wires the task's pages and
  records IPA -> kernel address).
- vCPU = a second kwemu CPU state (struct kw_cpu + kw_regs), bound to the
  calling thread. `hv_vcpu_run` runs kwemu at **EL1** on that state until an
  exit: an HVC/SMC, a stage-2 fault (MMIO: the VMM emulates the device and
  resumes), WFI, a trapped system-register access, the vtimer firing, or a
  forced exit / pending host AST (then return to user with
  HV_EXIT_REASON_CANCELED so the scheduler and signals keep working).
- Memory: kwemu translates guest VA -> IPA with the guest's own stage-1
  tables (TTBR0/1_EL1, TCR_EL1) and IPA -> our linear memory with the stage-2
  map: two-stage walk in kwemu's TLB fill; TLB flushes on guest TLBI and on
  hv_vm_unmap/protect.

## What kwemu lacks (it is an EL0 emulator today)

1. EL1 execution: PSTATE.EL/SPSel, SP_EL0/SP_EL1, ELR_EL1/SPSR_EL1/ESR_EL1/
   FAR_EL1, VBAR_EL1 exception entry for synchronous exceptions, IRQ/FIQ
   (from the vGIC) and SError; ERET.
2. The EL1 system registers Linux touches: SCTLR, TCR, TTBR0/1, MAIR, AMAIR,
   CONTEXTIDR, TPIDR_EL1, CPACR, CNTKCTL, PAR + AT instructions, the ID
   registers (from the capabilities trap), DC/IC maintenance, TLBI variants.
3. A guest stage-1 MMU (4K and 16K granules, 48-bit; AF/DBM), then stage 2.
4. Generic timer: CNTV_* / CNTP_* for the guest (virtual offset from
   `hv_vcpu_set_vtimer_offset`), exit on vtimer.
5. HVC/SMC as exits (PSCI is the VMM's: CPU_ON for SMP guests).
6. A per-vCPU kwemu state (kwemu supports several CPU states already).
7. Interrupt injection (`hv_vcpu_set_pending_interrupt` and the vGIC path).

kwemu's JIT tier works the same at EL1 (blocks keyed by physical page; guest
code writes are caught like QEMU-in-the-guest JITs are today: tested,
tests/darwin/probes/jitprobe.c).

## Effort (rough)

- Read out the trap ABI and shared structures: 1-2 days.
- kwemu EL1 + stage 1/2 + exceptions + timer: 1-2 weeks (the largest part;
  unkernel's kwemu has a clean decoder to extend; QEMU's target/arm is the
  reference for semantics).
- Kernel trap table, VM/vCPU objects, run loop, exits, preemption: 3-5 days.
- vGIC: if the framework does it in user space (likely on 26), small; else
  a GICv3 distributor/redistributor model: ~1 week.
- Then Virtualization.framework's own XPC service
  (com.apple.Virtualization.VirtualMachine) runs on top; its device models
  are user space. Validate with a minimal `hv_vm_create`/`hv_vcpu_run` C
  program first (HVC exit), then Linux under `vfkit`/lima vz, then Docker.

Performance: a guest on kwemu-at-EL1 is one emulation layer (like QEMU TCG on
the host), not two (QEMU TCG inside the guest today), so it would be roughly
an order of magnitude faster than the TCG route.
