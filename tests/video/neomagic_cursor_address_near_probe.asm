; nasm -f bin tests/video/neomagic_cursor_address_near_probe.asm -o NMCURC.COM
%define CURSOR_ADDRESS_NEAR_TEST 1
%include "tests/video/neomagic_cursor_visual_probe.asm"
