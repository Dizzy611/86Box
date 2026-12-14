; Real-DOS NM2093 16-bit transparency-key register-width batch.
; nasm -f bin tests/video/neomagic_keycopy16_wide_probe.asm -o NMK16W.COM
%define NM_KEYCOPY16_WIDE_CAPTURE 1
%define NM_KEYCOPY16_CAPTURE 1
%include "tests/video/neomagic_vram_32_offsets_probe.asm"
