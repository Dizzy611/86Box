; nasm -f bin tests/video/neomagic_cursor_address_swap_probe.asm -o NMCURS.COM
%define CURSOR_ADDRESS_SWAP_TEST 1
%include "tests/video/neomagic_cursor_visual_probe.asm"
