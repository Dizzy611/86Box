; Real-DOS NM2093 unkeyed and source-keyed host-transfer batch.
; nasm -f bin tests/video/neomagic_host_key_probe.asm -o NMHKEY.COM
%define NM_HOSTKEY_CAPTURE 1
%include "tests/video/neomagic_vram_32_offsets_probe.asm"
