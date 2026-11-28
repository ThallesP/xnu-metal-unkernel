#include <stdio.h>
#include <unistd.h>
int main(void) { printf("hello from pid %d\n", getpid()); fflush(stdout); write(1, "write ok\n", 9); return 0; }
