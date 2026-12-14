; Real-DOS NM2093 WinBench 79x13 transparent monochrome batch.
; nasm -f bin tests/video/neomagic_winbench_mono_probe.asm -o NMWBMON.COM
%define NM_WBMONO_CAPTURE 1
%include "tests/video/neomagic_vram_32_offsets_probe.asm"
