/* Layout for tools/macho/mkstatic.py: code at BASE+0x4000 (the Mach-O header page is BASE). */
ENTRY(start)
SECTIONS {
  . = 0x100004000;
  .text : { *(.text .text.*) *(.rodata .rodata.*) }
  . = ALIGN(0x4000);
  .data : { *(.data .data.*) *(.bss .bss.* COMMON) }
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
