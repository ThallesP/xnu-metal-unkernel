/*
 * Debugging: the receiver of a port name in the current task's space, for the
 * user trace (wasm_user_trace=3 prints it on every traced mach_msg2 send:
 * "who does this process wait on").
 */
#include <kern/task.h>
#include <ipc/ipc_space.h>
#include <ipc/ipc_entry.h>
#include <ipc/ipc_port.h>

extern void proc_name(int pid, char *buf, int size);

/* pid of the task holding the receive right of `name` (a send right in this
 * space), -1 if none or a kernel object; its name in buf */
int
xnu_wasm_port_receiver(mach_port_name_t name, char *buf, int size, mach_port_name_t *rname)
{
	ipc_space_t space = current_space();
	ipc_port_t port = IP_NULL;
	int pid = -1;

	buf[0] = '\0';
	*rname = 0;
	if (!MACH_PORT_VALID(name)) {
		return -1;
	}
	is_read_lock(space);
	if (is_active(space)) {
		ipc_entry_t e = ipc_entry_lookup(space, name);
		if (e != IE_NULL && (e->ie_bits & MACH_PORT_TYPE_PORT_RIGHTS) && e->ie_port != IP_NULL) {
			port = e->ie_port;
			ip_reference(port);
		}
	}
	is_read_unlock(space);
	if (port == IP_NULL) {
		return -1;
	}
	ip_mq_lock(port);
	pid = ipc_port_get_receiver_task_locked(port, NULL);
	if (pid >= 0) {
		*rname = ip_get_receiver_name(port);
	}
	if (pid < 0 && ip_active(port) && ip_in_space(port, ipc_space_kernel)) {
		strlcpy(buf, "kernel", size);
	}
	ip_mq_unlock(port);
	ip_release(port);
	if (pid >= 0) {
		proc_name(pid, buf, size);
	}
	return pid;
}
