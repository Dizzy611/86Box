; Real-DOS NM2093 cursor-disabled register write/read probe.
; nasm -f bin tests/video/neomagic_cursor_write_probe.asm -o NMCURW.COM
%define CURSOR_WRITE_PROBE 1
%include "tests/video/neomagic_cursor_read_probe.asm"
