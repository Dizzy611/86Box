; Real-DOS NM2093 WinBench monochrome and 8-bit linear blit batch.
; nasm -f bin tests/video/neomagic_winbench_probe.asm -o NMWB.COM
%define NM_WINBENCH_CAPTURE 1
%include "tests/video/neomagic_vram_32_offsets_probe.asm"
