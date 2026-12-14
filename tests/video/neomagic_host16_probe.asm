; Real-DOS NM2093 16-bit host-transfer batch.
; nasm -f bin tests/video/neomagic_host16_probe.asm -o NMH16.COM
%define NM_HOST16_CAPTURE 1
%include "tests/video/neomagic_vram_32_offsets_probe.asm"
