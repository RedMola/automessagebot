/* Memory layout of the Meowbit (STM32F401RE, 512K flash, 96K RAM). */
ENTRY(Reset_Handler)

MEMORY {
  /* The Meowbit bootloader owns the first 64 KiB, so the app starts at
     0x08010000. Its .uf2 files use that address too. */
  FLASH (rx)  : ORIGIN = 0x08010000, LENGTH = 448K
  RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 96K
}

_estack = ORIGIN(RAM) + LENGTH(RAM);

SECTIONS {
  .isr_vector : {
    KEEP(*(.isr_vector))
  } > FLASH

  .text : {
    *(.text*)
    *(.rodata*)
    . = ALIGN(4);
  } > FLASH

  /* Game ROM slot: magic, length, 32 KiB of space. Kept in flash so a patch
     tool can put a game into the .bin without a compiler. */
  .rom : {
    KEEP(*(.rom))
    . = ALIGN(4);
  } > FLASH

  _sidata = LOADADDR(.data);
  .data : {
    . = ALIGN(4);
    _sdata = .;
    *(.data*)
    . = ALIGN(4);
    _edata = .;
  } > RAM AT > FLASH

  .bss : {
    . = ALIGN(4);
    _sbss = .;
    *(.bss*)
    *(COMMON)
    . = ALIGN(4);
    _ebss = .;
  } > RAM

  /DISCARD/ : {
    *(.ARM.exidx*)
    *(.ARM.extab*)
  }
}
