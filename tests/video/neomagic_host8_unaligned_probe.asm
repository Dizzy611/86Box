; Real-DOS NM2093 partial-word 8-bit coordinate host-transfer batch.
; nasm -f bin tests/video/neomagic_host8_unaligned_probe.asm -o NMH8U.COM
%define NM_HOST8_CAPTURE 1
%define NM_HOST8_UNALIGNED 1
%include "tests/video/neomagic_vram_32_offsets_probe.asm"
