ENTRY(_start)
PHDRS { boot PT_LOAD FLAGS(7); twl PT_LOAD FLAGS(0x100004); }
SECTIONS {
  . = 0x02000000;
  .text : { KEEP(*(.start)) *(.text*) *(.rodata*) } :boot
  .data ALIGN(512) : { boot_data = .; *(.data*) } :boot
  .startup : { KEEP(*(.startup)) boot_image_end = .; } :boot
  .reserve (NOLOAD) : { KEEP(*(.reserve)) } :boot
  .bss (NOLOAD) : { . = ALIGN(4); zero_start = .; *(.bss*) *(COMMON) . = ALIGN(4); zero_end = .; } :boot
  ASSERT(zero_end <= 0x023d0000, "Insufficient stack space")
  .twl 0x02400000 : { LONG(DEFINED(ds_media) ? 0x43445a46 : 0x49445a46) . = . + 508; } :twl
  /DISCARD/ : { *(.init_array*) *(.fini_array*) *(.ARM.exidx*) *(.ARM.extab*) }
}
