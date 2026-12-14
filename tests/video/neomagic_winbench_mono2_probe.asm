; Real-DOS NM2093 WinBench transparent and opaque monochrome batch.
; nasm -f bin tests/video/neomagic_winbench_mono2_probe.asm -o NMWB2.COM
%define NM_WB2_CAPTURE 1
%include "tests/video/neomagic_vram_32_offsets_probe.asm"
