# Undefined symbols: 738

## arm64 machine layer (the wasm port replaces these): 597

- `osfmk/arm/pmap/pmap.c` (108): allow_data_exec, allow_stack_exec, arm_hardware_page_size, arm_pt_desc_size, arm_pt_root_size, compute_pmap_gc_throttle, coredumpok, dtrace_copyio_postflight, dtrace_copyio_preflight, fillPage, free_page_size_tt_count, free_tt_count ...
- `osfmk/arm64/machine_routines.c` (60): OSSynchronizeIO, cause_ast_check, current_thread, halt_all_cpus, high_MutexSpin, init_ast_check, low_MutexSpin, machine_boot_info, machine_cpu_reinit, machine_idle, machine_lockdown, machine_processor_shutdown ...
- `osfmk/arm/machine_routines_common.c` (42): machine_init, machine_max_runnable_latency, machine_perfcontrol_deadline_passed, machine_perfcontrol_running_timer_expire, machine_switch_perfcontrol_context, machine_switch_perfcontrol_state_update, machine_thread_going_off_core, machine_thread_going_on_core, machine_thread_group_blocked, machine_thread_group_deinit, machine_thread_group_flags_update, machine_thread_group_init ...
- `osfmk/arm64/loose_ends.c` (26): bcopy_phys, bzero_phys, bzero_phys_nc, copypv, ffs, ffsll, fls, flsll, ml_phys_read_64, ml_phys_read_byte, ml_phys_read_byte_64, ml_phys_read_double ...
- `osfmk/arm/cpu_common.c` (25): assert_ml_cpu_signal_is_enabled, ast_pending, cpu_broadcast_xcall, cpu_control, cpu_datap, cpu_exit_wait, cpu_info, cpu_info_count, cpu_number, cpu_signal, cpu_threadtype, cpu_type ...
- `osfmk/arm64/status.c` (23): _MachineStateCount, find_kern_regs, find_user_regs, get_user_regs, machine_thread_dup, machine_thread_function_pointers_convert_from_user, machine_thread_get_state, machine_thread_pc, machine_thread_reset_pc, machine_thread_set_state, machine_thread_state_convert_from_user, machine_thread_state_convert_to_user ...
- `osfmk/arm64/arm_vm_init.c` (21): gPhysBase, gPhysSize, gVirtBase, kernel_text_contains, max_mem, max_mem_actual, mem_actual, mem_size, phystokv, sane_size, segLINKB, segLOWESTTEXT ...
- `osfmk/arm/locks_arm.c` (17): arm_usimple_lock_init, atomic_exchange_abort, atomic_exchange_begin32, atomic_exchange_complete32, atomic_test_and_set32, kdp_lck_spin_is_acquired, lck_spin_alloc_init, lck_spin_assert, lck_spin_destroy, lck_spin_free, lck_spin_init, lck_spin_lock ...
- `osfmk/arm64/pcb.c` (17): call_continuation, consider_machine_adjust, consider_machine_collect, machine_csv, machine_stack_attach, machine_stack_detach, machine_stack_handoff, machine_switch_context, machine_tecs, machine_thread_create, machine_thread_destroy, machine_thread_init ...
- `osfmk/kdp/ml/arm/kdp_machdep.c` (17): kdp_call, kdp_exception, kdp_exception_ack, kdp_getc, kdp_machine_get_breakinsn, kdp_machine_hostinfo, kdp_machine_ioport_read, kdp_machine_ioport_write, kdp_machine_msr64_read, kdp_machine_msr64_write, kdp_machine_read_regs, kdp_machine_write_regs ...
- `pexpert/arm/pe_init.c` (16): PE_current_console, PE_display_icon, PE_i_can_has_debugger, PE_init_iokit, PE_init_panicheader, PE_init_socd_client, PE_initialize_console, PE_lockdown_iokit, PE_read_socd_client_buffer, PE_stub_poll_input, PE_sync_panic_buffers, PE_update_panicheader_nestedpanic ...
- `bsd/dev/arm64/dtrace_isa.c` (15): dtrace_flush_caches, dtrace_getarg, dtrace_getipl, dtrace_getpcstack, dtrace_getreg, dtrace_getufpstack, dtrace_getupcstack, dtrace_getustackdepth, dtrace_getvmreg, dtrace_livedump, dtrace_membar_consumer, dtrace_membar_producer ...
- `osfmk/arm/rtclock.c` (13): absolutetime_to_microtime, absolutetime_to_nanoseconds, clock_get_system_microtime, clock_get_system_nanotime, clock_gettimeofday_set_commpage, clock_interval_to_absolutetime_interval, clock_timebase_info, mach_absolute_time, mach_approximate_time, machine_delay_until, nanoseconds_to_absolutetime, nanotime_to_absolutetime ...
- `osfmk/arm/commpage/commpage.c` (13): commpage_populate, commpage_set_memory_pressure, commpage_set_remotetime_params, commpage_set_timestamp, commpage_text_populate, commpage_update_active_cpus, commpage_update_atm_diagnostic_config, commpage_update_boottime, commpage_update_dof, commpage_update_dyld_flags, commpage_update_kdebug_state, commpage_update_mach_approximate_time ...
- `osfmk/arm/arm_init.c` (11): PAGE_SHIFT_CONST, disable_iolog_serial_output, enable_dklog_serial_output, interrupt_masked_debug_mode, page_shift_user32, pmap_first_pnum, sched_preemption_disable_debug_mode, serial_console_enabled, static_kernelcache, version, vm_kernel_slide
- `osfmk/arm64/copyio.c` (10): copyin, copyin_atomic32, copyin_atomic32_wait_if_equals, copyin_atomic64, copyinstr, copyout, copyout_atomic32, copyout_atomic64, copysize_limit_panic, verify_write
- `osfmk/arm/model_dep.c` (8): DebuggerXCallEnter, DebuggerXCallReturn, SavePanicInfo, osversion, panic_print_symbol_name, paniclog_flush, print_curr_backtrace, wait_while_mp_kdp_trap
- `osfmk/arm/arm_timer.c` (8): timer_call_cpu, timer_call_get_priority_params, timer_call_nosync_cpu, timer_queue_assign, timer_queue_cancel, timer_queue_cpu, timer_resort_threshold, timer_resync_deadlines
- `osfmk/arm64/machine_routines_asm.s` (7): dtrace_nofault_copy16, dtrace_nofault_copy32, dtrace_nofault_copy64, dtrace_nofault_copy8, fill32_dczva, fill32_nt, hw_lck_ticket_reserve_orig_allow_invalid
- `bsd/dev/arm64/fasttrap_isa.c` (7): fasttrap_pid_getarg, fasttrap_pid_probe, fasttrap_return_probe, fasttrap_tracepoint_init, fasttrap_tracepoint_install, fasttrap_tracepoint_remove, fasttrap_usdt_getarg
- `osfmk/kdp/ml/arm/kdp_vm.c` (7): kdp_machine_phys_read, kdp_machine_phys_write, kdp_machine_vm_read, kdp_machine_vm_write, kdp_vtophys, kern_collect_userth_state, kern_collect_userth_state_size
- `osfmk/arm64/cpu.c` (6): arm64_ipi_test, cpu_cluster_id, cpu_sleep, cpu_start, expecting_ipi_wfe_timeout_mt, machine_track_platform_idle
- `osfmk/arm/cpuid.c` (6): arm_debug_info, arm_mvfp_info, cache_info, cache_info_type, cpuid_get_cpufamily, cpuid_get_cpusubfamily
- `bsd/dev/arm64/conf.c` (6): bdevsw, cdevsw_flags, chrtoblk, chrtoblk_set, nblkdev, nchrdev
- `osfmk/arm/counter.c` (6): counter_add(unsigned long long**, unsigned long long), counter_add_preemption_disabled(unsigned long long**, unsigned long long), counter_dec(unsigned long long**), counter_dec_preemption_disabled(unsigned long long**), counter_inc(unsigned long long**), counter_inc_preemption_disabled(unsigned long long**)
- `osfmk/arm64/machine_task.c` (6): machine_task_get_state, machine_task_init, machine_task_process_signature, machine_task_set_state, machine_task_terminate, machine_thread_inherit_taskwide
- `pexpert/arm/pe_kprintf.c` (5): PE_kputc, disable_serial_output, kprintf, serial_getc, serial_putc_options
- `osfmk/arm/preemption_disable.c` (5): abandon_preemption_disable_measurement, get_preemption_level, get_preemption_level_for_thread, preemption_disable_get_max_durations, preemption_disable_reset_max_durations
- `osfmk/arm64/arm64_hypercall.c` (5): hvg_hcall_get_bootsessionuuid, hvg_hcall_get_mabs_offset, hvg_hcall_set_coredump_data, hvg_hcall_trigger_dump, hvg_is_hcall_available
- `osfmk/arm/pmap/pmap_data.c` (5): mapping_adjust, pmap_find_io_attr, pmap_release_pages_fast, pmap_require, pmap_wcrt_on_non_dram_count_get
- `bsd/dev/arm/cpu_memcmp_mask.s` (5): os_memcmp_mask_16B, os_memcmp_mask_32B, os_memcmp_mask_48B, os_memcmp_mask_64B, os_memcmp_mask_80B
- `pexpert/arm/hwtrace/hwtrace.c` (4): PE_arm_debug_and_trace_initialized, PE_arm_debug_enable_trace, PE_panic_hook, pe_arm_debug_init_late
- `bsd/dev/arm/stubs.c` (4): copyoutstr, copystr, copywithin, objc_bp_assist_cfg_np
- `osfmk/arm/pmap/pmap_ppl_interface.c` (4): mapping_free_prime, pmap_ledger_alloc, pmap_ledger_free, pmap_ledger_verify_size
- `osfmk/arm64/caches_asm.s` (3): FlushPoC_DcacheRegion, flush_dcache64, invalidate_icache
- `bsd/dev/arm/cons.c` (3): cdevsw, copy_constty, set_constty
- `osfmk/arm/caches.c` (3): dcache_incoherent_io_flush64, dcache_incoherent_io_store64, flush_dcache
- `bsd/dev/arm64/fbt_arm.c` (3): fbt_invop, fbt_perfCallback, fbt_provide_probe
- `bsd/dev/arm/unix_signal.c` (3): machine_exception, sendsig, sigreturn
- `osfmk/arm/pal_routines.c` (3): pal_serial_getc, pal_serial_init, pal_serial_putc_nocr
- `osfmk/arm64/sleh.c` (3): tempDTraceTrapHook, thread_exception_return, thread_syscall_return
- `pexpert/arm/pe_consistent_debug.c` (2): PE_consistent_debug_enabled, PE_consistent_debug_register
- `osfmk/arm64/bzero.s` (2): bzero, secure_memset
- `bsd/dev/arm/km.c` (2): cons_cinput, kminit
- `osfmk/arm64/bsd_arm64.c` (2): dtrace_get_cpu_int_stack_top, thread_setsinglestep
- `osfmk/arm64/lock_ticket_pv.c` (2): hw_lck_ticket_lock_wait_pv, hw_lck_ticket_unlock_kick_pv
- `osfmk/arm64/cswitch.s` (2): machine_load_context, machine_set_current_thread
- `osfmk/arm64/locore.s` (2): ml_panic_trap_to_debugger, thread_bootstrap_return
- `osfmk/arm64/static_if.c` (2): ml_static_if_entry_patch, ml_static_if_flush_icache
- `bsd/dev/arm64/sdt_arm.c` (2): sdt_getarg, sdt_invop
- `osfmk/arm64/strnlen.s` (2): strlen, strnlen
- `pexpert/arm/pe_bootargs.c` (1): PE_boot_args
- `osfmk/arm64/WKdmCompress_16k.s` (1): WKdm_compress_16k
- `osfmk/arm64/WKdmDecompress_16k.s` (1): WKdm_decompress_16k
- `osfmk/arm64/alternate_debugger.c` (1): alternate_debugger_init
- `osfmk/arm64/machine_remote_time.c` (1): bt_init_flag
- `osfmk/arm/data.s` (1): kd_early_buffer
- `osfmk/arm64/lz4_decode_arm64.s` (1): lz4_decode_asm
- `osfmk/arm64/lz4_encode_arm64.s` (1): lz4_encode_2gb
- `osfmk/arm64/memcmp_zero.s` (1): memcmp_zero_ptr_aligned
- `bsd/dev/arm/kern_machdep.c` (1): ml_grade_binary
- `bsd/dev/arm/cpu_copy_in_cksum.s` (1): os_cpu_copy_in_cksum
- `bsd/dev/arm/cpu_in_cksum.s` (1): os_cpu_in_cksum_mbuf
- `osfmk/arm64/sptm/arm_init_sptm.c` (1): osbuild_config
- `osfmk/arm64/bcopy.s` (1): ovbcopy
- `osfmk/arm64/lowmem_vectors.c` (1): patch_low_glo_vm_page_info
- `osfmk/arm64/sme.c` (1): sme_max_svl_b
- `osfmk/arm64/strncmp.s` (1): strncmp
- `bsd/dev/arm/systemcalls.c` (1): unix_syscall_return

## not defined in the open-source tree: 104

- `-` (104): IOUserServer::Panic_Impl(char const*), PE_esdm_fuses, PE_state, PE_vmm_present, TLockTimeOut, __ashlti3, __firehose_buffer_create, __firehose_buffer_tracepoint_flush, __firehose_buffer_tracepoint_reserve, __firehose_kernel_configuration_valid, __firehose_merge_updates, __llvm_profile_get_size_for_buffer_internal ...

## machine-independent, but its file is not in the link: 31

- `osfmk/kdp/kdp_core.c` (16): dumped_kernel_core, kdp_core_handle_encryption_available, kdp_core_handle_lz4_available, kdp_core_handle_new_encryption_key, kdp_core_init, kdp_core_output, kdp_core_polled_io_polled_file_available, kdp_core_polled_io_polled_file_unavailable, kdp_has_polled_corefile, kdp_polled_corefile_error, kdp_polled_corefile_mode, kdp_reset_output_vars ...
- `bsd/skywalk/mem/skmem_test.c` (3): skmem_test_enabled, skmem_test_fini, skmem_test_init
- `osfmk/i386/machine_routines.c` (2): LockTimeOut, MutexSpin
- `bsd/skywalk/lib/cuckoo_hashtable_test.c` (2): cht_test_fini, cht_test_init
- `bsd/dev/dtrace/fasttrap.c` (2): dtrace_pid_probe_ptr, dtrace_return_probe_ptr
- `osfmk/kern/zalloc.c` (2): rorgn_begin, rorgn_end
- `bsd/net/kctl_test.c` (1): kctl_test_init
- `osfmk/kperf/kperfbsd.c` (1): kperf_debug_level
- `osfmk/i386/locks_i386.c` (1): lock_panic_timeout
- `osfmk/vm/vm_user.c` (1): mach_vm_remap

## IOKit / libkern C++ not in the link: 6

- `iokit/Kernel/IOCPU.cpp` (2): IOCPUInitialize(), IOCPUSleepKernel()
- `iokit/bsddev/IOKitBSDInit.cpp` (2): kdp_core_ramdisk_addr, kdp_core_ramdisk_size
- `libkern/c++/OSKext.cpp` (2): vm_kernel_builtinkmod_text, vm_kernel_builtinkmod_text_end

