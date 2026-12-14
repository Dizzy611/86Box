; Real-DOS NM2093 600c0a08 control-field comparison.
; nasm -f bin tests/video/neomagic_fillflags_probe.asm -o NMFLG.COM
%define NM_FILLFLAGS_CAPTURE 1
%include "tests/video/neomagic_vram_32_offsets_probe.asm"
