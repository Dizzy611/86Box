; Real-DOS NM2093 16-bit source-keyed linear copy batch.
; nasm -f bin tests/video/neomagic_keycopy16_probe.asm -o NMK16.COM
%define NM_KEYCOPY16_CAPTURE 1
%include "tests/video/neomagic_vram_32_offsets_probe.asm"
