/*
 * Every thread's user stack of a process, on the console: what `sample`
 * does, without its symbolication (CoreSymbolication over the shared cache
 * takes minutes under emulation). `sysctl kern.wasm_ustack=PID`
 * (port/bsd-wasm/wasm_ustack_sysctl.c) prints
 *   xnu-wasm: ustack pid N tid T pc P lr L fp-chain: A B C ...
 * per thread; symbolize with -disable_aslr and work/bin/cache-sym (shared
 * cache) or lldb on the executable.
 */
#include <kern/thread.h>
#include <kern/task.h>
#include <kern/queue.h>
#include <vm/vm_map_xnu.h>
#include <vm/vm_kern_xnu.h>
#include <arm/thread.h>
#include <mach/arm/thread_status.h>

void
xnu_wasm_ustack_dump(task_t task, int pid)
{
	thread_t th;
	vm_map_t map = get_task_map(task);

	task_lock(task);
	queue_iterate(&task->threads, th, thread_t, task_threads) {
		if (th->machine.upcb == NULL) {
			continue;
		}
		arm_saved_state64_t *ss = saved_state64(th->machine.upcb);
		uint64_t fp = ss->fp;
		printf("xnu-wasm: ustack pid %d tid 0x%llx pc 0x%llx lr 0x%llx fp-chain:", pid, (unsigned long long)th->thread_id,
		    ss->pc, ss->lr);
		for (int i = 0; i < 24 && fp != 0 && (fp & 7) == 0; i++) {
			uint64_t frame[2];
			if (copyinmap(map, fp, frame, sizeof(frame)) != KERN_SUCCESS || frame[1] == 0) {
				break;
			}
			printf(" 0x%llx", frame[1] & 0x0000ffffffffffffULL);
			if (frame[0] <= fp) {
				break;
			}
			fp = frame[0];
		}
		printf("\n");
	}
	task_unlock(task);
}
