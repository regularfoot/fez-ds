ENTRY(_start)
PHDRS { boot PT_LOAD FLAGS(7); twl PT_LOAD FLAGS(0x100004); }
SECTIONS {
  . = 0x03800000;
  .text : { KEEP(*(.start)) *(.text*) *(.rodata*) *(.data*) } :boot
  .bss (NOLOAD) : { . = ALIGN(4); zero_start = .; *(.bss*) *(COMMON) . = ALIGN(4); zero_end = .; } :boot
  ASSERT(zero_end <= 0x0380c000, "Insufficient ARM7 stack space")
  .twl 0x02e80000 : { LONG(DEFINED(ds_media) ? 0x43445a46 : 0x49445a46) . = . + 508; } :twl
  /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) }
}
