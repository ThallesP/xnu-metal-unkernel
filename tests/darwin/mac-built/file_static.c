#include "sys.h"

static int run(const char *arg) {
  const char *path = arg ? arg : "/test/hello.c";
  long fd = sys3(5, path, 0, 0);  // open(path, O_RDONLY)
  if (fd < 0 || fd > 1024) { puts1("FAIL open\n"); return 1; }
  char buf[256];
  long n = sys3(3, fd, buf, sizeof buf);
  sys3(6, fd, 0, 0);
  long line = 0;
  while (line < n && buf[line] != '\n') line++;
  sys3(4, 1, buf, line < n ? line + 1 : n);
  return 0;
}
