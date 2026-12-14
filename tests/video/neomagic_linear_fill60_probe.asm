; Real-DOS NM2093 600c0a08 linear fill and trigger comparison.
; nasm -f bin tests/video/neomagic_linear_fill60_probe.asm -o NMF60.COM
%define NM_FILL60_CAPTURE 1
%include "tests/video/neomagic_vram_32_offsets_probe.asm"
