/* Places patches.c in the padding between the code and the data of the game. The first bytes of the
 * padding (0x3da0a0) end the game's list of exception frames and must stay zero. */
PATCHES = BASE + 0x3da100;
PATCHES_END = BASE + 0x3dc000;

/* Thumb functions have the lowest bit set. */
game_serialize_common_address = BASE + 0x00a80d;
game_rooms_listed = BASE + 0x018f05;
game_deserialize_room = BASE + 0x01a117;
game_read_uint_vector = BASE + 0x0b29a5;
game_read_bool_vector = BASE + 0x0b2c29;
game_read_buffer = BASE + 0x0cb5d1;
game_read_endpoint = BASE + 0x0cb639;
game_write_endpoint = BASE + 0x0cb9b7;
game_serialize_voice_event = BASE + 0x17f981;
game_demonware_connection = BASE + 0x42c178;

SECTIONS {
    . = PATCHES;
    .text : { KEEP(*(.entry)) *(.text .text.*) *(.rodata .rodata.*) }
    .writable : { *(.data .data.* .bss .bss.* COMMON .got .got.*) }
    /DISCARD/ : { *(.ARM.exidx* .ARM.extab* .ARM.attributes .comment .note.*) }
}
ASSERT(SIZEOF(.writable) == 0, "patches.c must not use writable data")
ASSERT(ADDR(.text) + SIZEOF(.text) <= PATCHES_END, "patches.c is too large")
