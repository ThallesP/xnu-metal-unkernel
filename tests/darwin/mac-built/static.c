__attribute__((naked)) void _start(void) {
  __asm__ volatile(
    "mov x0, #1\n adr x1, Lmsg\n mov x2, #3\n mov x16, #4\n svc #0x80\n"
    "mov x0, #0\n mov x16, #1\n svc #0x80\n"
    "Lmsg: .ascii \"hi\\n\"\n .p2align 2\n");
}
