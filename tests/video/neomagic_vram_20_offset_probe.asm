; Real-DOS NM2093 20x20 GXand source-offset comparison.
; nasm -f bin tests/video/neomagic_vram_20_offset_probe.asm -o NM20BIT.COM
%define NM20_CAPTURE 1
%include "tests/video/neomagic_vram_32_offsets_probe.asm"
