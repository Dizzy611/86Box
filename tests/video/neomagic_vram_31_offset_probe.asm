; Real-DOS NM2093 31-pixel GXorInverted source-offset comparison.
; nasm -f bin tests/video/neomagic_vram_31_offset_probe.asm -o NM31BIT.COM
%define NM31_CAPTURE 1
%include "tests/video/neomagic_vram_32_offsets_probe.asm"
