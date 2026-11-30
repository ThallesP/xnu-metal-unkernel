/*
 * Boot-arg wasm_vmwatch=N: every N seconds a kernel thread prints the VM's
 * state in one line (free/active/inactive/wired pages, the compressor's
 * segments and pages, its swapout queues, swap files and slots, which VM
 * threads are running), so a stall under memory pressure shows what the VM
 * is doing (or not) without a debugger:
 *
 *   xnu-wasm: vm: free 812 act 1200 inact 900 wire 4100 | cseg 310 cpages 52000 age 300 swq 0/12/0 out 0 | swapfiles 1 segs 3/256 | swapper 1 swapout 0
 */
#include <kern/thread.h>
#include <kern/startup.h>
#include <kern/clock.h>
#include <kern/debug.h>
#include <pexpert/pexpert.h>

extern unsigned int vm_page_free_count, vm_page_active_count, vm_page_inactive_count, vm_page_wire_count,
    vm_page_speculative_count, vm_page_throttled_count, vm_page_anonymous_count;
extern uint32_t c_segment_count, c_segment_pages_compressed, c_age_count, c_early_swapout_count,
    c_regular_swapout_count, c_late_swapout_count, c_swappedout_count, c_major_count;
extern int vm_num_swap_files, compaction_swapper_running, compaction_swapper_awakened;
extern unsigned int vm_swapfile_total_segs_alloced, vm_swapfile_total_segs_used;
extern bool vm_swapout_thread_running;
extern boolean_t vm_swapfile_create_needed;
extern int vm_swapfile_create_thread_running;

static int wasm_vmwatch_secs;

static void
wasm_vmwatch_thread(__unused void *arg, __unused wait_result_t wr)
{
	for (;;) {
		printf("xnu-wasm: vm: free %u act %u inact %u spec %u thr %u wire %u anon %u | cseg %u cpages %u age %u major %u"
		    " swq %u/%u/%u out %u | swapfiles %d segs %u/%u create %d/%d | swapper %d/%d swapout %d\n",
		    vm_page_free_count, vm_page_active_count, vm_page_inactive_count, vm_page_speculative_count,
		    vm_page_throttled_count, vm_page_wire_count, vm_page_anonymous_count,
		    c_segment_count, c_segment_pages_compressed, c_age_count, c_major_count,
		    c_early_swapout_count, c_regular_swapout_count, c_late_swapout_count, c_swappedout_count,
		    vm_num_swap_files, vm_swapfile_total_segs_used, vm_swapfile_total_segs_alloced,
		    (int)vm_swapfile_create_needed, vm_swapfile_create_thread_running,
		    compaction_swapper_running, compaction_swapper_awakened, (int)vm_swapout_thread_running);
		delay((uint64_t)wasm_vmwatch_secs * USEC_PER_SEC);
	}
}

static void
wasm_vmwatch_start(void)
{
	thread_t th;
	if (!PE_parse_boot_argn("wasm_vmwatch", &wasm_vmwatch_secs, sizeof(wasm_vmwatch_secs)) || wasm_vmwatch_secs <= 0) {
		return;
	}
	if (kernel_thread_start(wasm_vmwatch_thread, NULL, &th) == KERN_SUCCESS) {
		thread_deallocate(th);
	}
}
STARTUP(EARLY_BOOT, STARTUP_RANK_LAST, wasm_vmwatch_start);
