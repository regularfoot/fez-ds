ENTRY(_start)
PHDRS { code PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); }
MEMORY { main (rwx) : ORIGIN = 0x02040000, LENGTH = 3648K }
cartridge = 0x023e4100;
SECTIONS {
  .text : { KEEP(*(.start)) *(.text*) *(.rodata*) } >main :code
  .data : { *(.data*) } >main :data
  /* The village launcher refuses overlays larger than 512 KiB. */
  ASSERT(. <= ORIGIN(main) + 512K, "Campaign binary exceeds the launcher limit")
  .bss (NOLOAD) : { . = ALIGN(8); zero_start = .; *(.bss*) *(COMMON) . = ALIGN(8); zero_end = .; } >main :data
  /DISCARD/ : { *(.init_array*) *(.fini_array*) *(.ARM.exidx*) *(.ARM.extab*) }
}
