#include "sys.h"

static int run(const char *arg) {
  (void)arg;
  puthex("mach_reply_port ", sys3(-26, 0, 0, 0));
  puthex("thread_self     ", sys3(-27, 0, 0, 0));
  puthex("task_self       ", sys3(-28, 0, 0, 0));
  puthex("host_self       ", sys3(-29, 0, 0, 0));
  return 0;
}
