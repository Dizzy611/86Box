; Real-DOS NM2093 video-memory monochrome source offset comparison.
; nasm -f bin tests/video/neomagic_vram_offset_probe.asm -o NMOFF.COM
; nasm -D OFFSET_30 -f bin tests/video/neomagic_vram_offset_probe.asm -o NMOFF3.COM
bits 16
cpu 386
org 0x100

%ifdef OFFSET_30
%define SECOND_OFFSET 0x30
%define CAPTURE_NAME 'NMOFF3.BIN'
%define CAPTURE_SIGNATURE 'NMOFF003'
%else
%define SECOND_OFFSET 0x20
%define CAPTURE_NAME 'NMOFF.BIN'
%define CAPTURE_SIGNATURE 'NMOFF001'
%endif

%define X 32
%define Y 610
%define PITCH 1600
%define PIXEL_OFFSET (Y * PITCH + X * 2)
%define SOURCE_OFFSET 0x10e000
%define SOURCE_SIZE 512
%define POLL_LIMIT 65536

start:
    push cs
    pop ds
    push cs
    pop es
    cld
    mov dx, intro
    call print
    smsw ax
    test al, 1
    jnz wrong_environment
    mov ax, 0x1600
    int 0x2f
    cmp al, 0
    je .real_dos
    cmp al, 0x80
    jne wrong_environment
.real_dos:
    mov ah, 0x0f
    int 0x10
    cmp al, 3
    jne wrong_environment

    mov ax, 0x4300
    int 0x2f
    cmp al, 0x80
    jne no_xms
    mov ax, 0x4310
    int 0x2f
    mov [xms_entry], bx
    mov [xms_entry + 2], es
    push cs
    pop es
    mov ah, 7
    call far [xms_entry]
    mov [xms_before], ax
    mov ah, 5
    call far [xms_entry]
    cmp ax, 1
    jne no_xms
    mov byte [xms_acquired], 1
    mov ah, 7
    call far [xms_entry]
    mov [xms_after], ax

    mov ax, 0xb101
    int 0x1a
    jc no_device
    cmp ah, 0
    jne no_device
    cmp edx, 0x20494350
    jne no_device
    mov ax, 0xb102
    mov cx, 3
    mov dx, 0x10c8
    xor si, si
    int 0x1a
    jc no_device
    cmp ah, 0
    jne no_device
    mov [pci_device], bx
    mov ax, 0xb109
    mov di, 4
    int 0x1a
    jc no_device
    cmp ah, 0
    jne no_device
    and cx, 7
    cmp cx, 3
    jne no_device
    mov bx, [pci_device]
    mov ax, 0xb10a
    mov di, 0x10
    int 0x1a
    jc no_device
    cmp ah, 0
    jne no_device
    test ecx, 7
    jnz no_device
    test ecx, 0x003ffff0
    jnz no_device
    and ecx, 0xffc00000
    jz no_device
    cmp ecx, 0xffc00000
    je no_device
    mov [bar], ecx

    xor cx, cx
    mov dx, filename
    mov ah, 0x5b
    int 0x21
    jc create_failed
    mov [handle], ax
    mov ax, 0x4f01
    mov cx, 0x114
    mov di, mode_info
    int 0x10
    cmp ax, 0x004f
    jne write_capture
    mov ax, [mode_info]
    and ax, 0x11
    cmp ax, 0x11
    jne write_capture
    cmp word [mode_info + 16], PITCH
    jne write_capture
    cmp word [mode_info + 18], 800
    jne write_capture
    cmp word [mode_info + 20], 600
    jne write_capture
    cmp byte [mode_info + 25], 16
    jne write_capture
    cmp byte [mode_info + 27], 6
    jne write_capture
    cmp word [mode_info + 31], 0x0b05
    jne write_capture
    cmp word [mode_info + 33], 0x0506
    jne write_capture
    cmp word [mode_info + 35], 0x0005
    jne write_capture
    mov byte [mode_set], 1
    mov ax, 0x4f02
    mov bx, 0x114
    int 0x10
    cmp ax, 0x004f
    jne write_capture

    mov bx, [pci_device]
    mov ax, 0xb109
    mov di, 4
    int 0x1a
    jc write_capture
    cmp ah, 0
    jne write_capture
    and cx, 7
    cmp cx, 3
    jne write_capture
    mov bx, [pci_device]
    mov ax, 0xb10a
    mov di, 0x10
    int 0x1a
    jc write_capture
    cmp ah, 0
    jne write_capture
    and ecx, 0xfffffff0
    cmp ecx, [bar]
    jne write_capture

    pushf
    cli
    push fs
    mov dx, 0x3ce
    in al, dx
    mov [old_index], al
    mov al, 9
    out dx, al
    inc dx
    in al, dx
    mov [old_lock], al
    mov al, 0x26
    out dx, al
    dec dx
    mov al, 0x11
    out dx, al
    inc dx
    in al, dx
    mov [old_gr11], al
    or al, 0xc0
    out dx, al
    in al, dx
    and al, 0xc0
    cmp al, 0xc0
    jne restore

    xor eax, eax
    mov ax, cs
    shl eax, 4
    add eax, gdt
    mov [gdtr + 2], eax
    o32 sgdt [old_gdtr]
    o32 lgdt [gdtr]
    mov eax, cr0
    or al, 1
    mov cr0, eax
    jmp short $+2
    mov ax, 8
    mov fs, ax
    mov eax, cr0
    and al, 0xfe
    mov cr0, eax
    jmp short $+2
    o32 lgdt [old_gdtr]

    ; Require two samples inconsistent with the low-memory marker.
    xor eax, eax
    mov ax, cs
    shl eax, 4
    add eax, a20_marker + 0x100000
    mov edi, eax
    mov dl, [a20_marker]
    mov byte [a20_marker], 0xa6
    mov al, [fs:edi]
    mov [a20_first], al
    mov byte [a20_marker], 0x3c
    mov al, [fs:edi]
    mov [a20_second], al
    mov [a20_marker], dl
    cmp byte [a20_first], 0xa6
    jne .a20_distinct
    cmp byte [a20_second], 0x3c
    je restore
.a20_distinct:
    mov al, [a20_first]
    cmp al, [a20_second]
    jne restore
    mov byte [a20_verified], 1

    mov edi, [bar]
    add edi, 0x200000
    mov eax, [fs:edi]
    mov [initial_status], eax
    test al, 1
    jnz restore
    cmp al, 0xff
    je restore

    mov ebx, [bar]
    add ebx, PIXEL_OFFSET
    mov si, original
    call read_pixels
    mov byte [saved], 1
    mov si, seed
    call write_pixels
    mov si, baseline
    call read_pixels
    mov si, baseline
    mov dx, 0x1234
    call all_equal
    jne restore_pixels
    mov dword [fs:edi + 0x0c], 0x0000f800
    mov dword [fs:edi + 0x04], 0x620c0e08
    mov dword [fs:edi + 0x2c], (Y << 16) | X
    mov dword [fs:edi + 0x30], (16 << 16) | 16
    call wait_idle
    mov [baseline_status], eax
    jc timeout
    mov si, baseline
    call read_pixels
    mov si, baseline
    mov dx, 0xf800
    call all_equal
    jne restore_pixels
    mov byte [baseline_ok], 1

    mov si, seed
    call write_pixels
    mov esi, [bar]
    add esi, SOURCE_OFFSET
    xor ecx, ecx
.save_source:
    mov al, [fs:esi + ecx]
    mov [source_original + ecx], al
    mov al, [source_seed + ecx]
    mov [fs:esi + ecx], al
    inc ecx
    cmp ecx, SOURCE_SIZE
    jne .save_source
    mov byte [source_saved], 1
    xor ecx, ecx
.verify_source:
    mov al, [source_seed + ecx]
    cmp al, [fs:esi + ecx]
    jne restore_source
    inc ecx
    cmp ecx, SOURCE_SIZE
    jne .verify_source
    mov byte [source_verified], 1
    mov dword [fs:edi + 0x0c], 0x0000ffff
    mov dword [fs:edi + 0x10], 0
    mov dword [fs:edi + 0x04], 0x620b0e40
    mov dword [fs:edi + 0x20], 0x10
    mov dword [fs:edi + 0x24], SOURCE_OFFSET
    mov dword [fs:edi + 0x2c], (Y << 16) | X
    mov dword [fs:edi + 0x30], (16 << 16) | 16
    mov byte [transfer_started], 1
    mov eax, [fs:edi]
    mov [start_status], eax
    call wait_quiescent
    mov [final_status], eax
    mov [remaining], ecx
    jc timeout
    mov si, transferred
    call read_pixels
    mov byte [transfer_complete], 1
    xor ecx, ecx
.check_first:
    mov eax, ecx
    shr eax, 4
    shl eax, 3
    mov edx, ecx
    and edx, 15
    mov ebp, edx
    shr ebp, 3
    add eax, ebp
    and edx, 7
    mov bl, 0x80
    push cx
    mov cl, dl
    shr bl, cl
    pop cx
    test [source_seed + eax], bl
    mov ax, 0xffff
    jz .check_pixel
    mov ax, 0x1234
.check_pixel:
    cmp ax, [transferred + ecx * 2]
    jne .first_mismatch
    inc ecx
    cmp ecx, 256
    jne .check_first
    mov byte [first_matches], 1
    jmp .check_source_seed
.first_mismatch:
    mov ebx, [bar]
    add ebx, PIXEL_OFFSET
    jmp restore_source
.check_source_seed:
    mov ebx, [bar]
    add ebx, PIXEL_OFFSET
    mov esi, [bar]
    add esi, SOURCE_OFFSET
    xor ecx, ecx
.source_unchanged:
    mov al, [source_seed + ecx]
    cmp al, [fs:esi + ecx]
    jne restore_source
    inc ecx
    cmp ecx, SOURCE_SIZE
    jne .source_unchanged
    mov byte [source_unchanged], 1
    ; Do not compare the second operation against the first one's output.
    mov si, seed
    call write_pixels
    mov si, restored
    call read_pixels
    mov si, restored
    mov dx, 0x1234
    call all_equal
    jne restore_source
    mov dword [fs:edi + 0x0c], 0x0000ffff
    mov dword [fs:edi + 0x10], 0
    mov dword [fs:edi + 0x04], 0x620b0e40
    mov dword [fs:edi + 0x20], SECOND_OFFSET
    mov dword [fs:edi + 0x24], SOURCE_OFFSET
    mov dword [fs:edi + 0x2c], (Y << 16) | X
    mov dword [fs:edi + 0x30], (16 << 16) | 16
    mov byte [second_started], 1
    mov eax, [fs:edi]
    mov [second_start], eax
    call wait_quiescent
    mov [second_final], eax
    mov [second_remaining], ecx
    jc timeout
    mov si, transferred_second
    call read_pixels
    mov byte [second_complete], 1
restore_source:
    mov esi, [bar]
    add esi, SOURCE_OFFSET
    xor ecx, ecx
.restore_source:
    mov al, [source_original + ecx]
    mov [fs:esi + ecx], al
    inc ecx
    cmp ecx, SOURCE_SIZE
    jne .restore_source
    xor ecx, ecx
.check_source:
    mov al, [source_original + ecx]
    cmp al, [fs:esi + ecx]
    jne restore_pixels
    inc ecx
    cmp ecx, SOURCE_SIZE
    jne .check_source
    mov byte [source_restored], 1
    jmp restore_pixels
timeout:
    mov byte [reboot_needed], 1
    jmp restore
restore_pixels:
    mov si, original
    call write_pixels
    mov si, restored
    call read_pixels
    mov si, original
    mov di, restored
    mov cx, 256
    repe cmpsw
    jne restore
    mov byte [pixels_restored], 1
restore:
    mov dx, 0x3ce
    mov al, 0x11
    out dx, al
    inc dx
    mov al, [old_gr11]
    out dx, al
    dec dx
    mov al, 9
    out dx, al
    inc dx
    mov al, [old_lock]
    out dx, al
    dec dx
    mov al, [old_index]
    out dx, al
    pop fs
    popf

write_capture:
    mov bx, [handle]
    mov dx, output
    mov cx, output_end - output
    mov ah, 0x40
    int 0x21
    jc write_failed
    cmp ax, output_end - output
    jne write_failed
    mov bx, [handle]
    mov ah, 0x3e
    int 0x21
    jc io_failed
    cmp byte [reboot_needed], 0
    jne reboot_exit
    call restore_text
    cmp byte [baseline_ok], 1
    jne incomplete
    cmp byte [transfer_complete], 1
    jne incomplete
    cmp byte [second_complete], 1
    jne incomplete
    cmp byte [pixels_restored], 1
    jne incomplete
    cmp byte [source_restored], 1
    jne incomplete
    mov dx, success
    jmp finish

read_pixels:
    mov edx, 16
.row:
    xor ecx, ecx
.column:
    mov ax, [fs:ebx + ecx]
    mov [si], ax
    add si, 2
    add ecx, 2
    cmp ecx, 32
    jne .column
    add ebx, PITCH
    dec edx
    jnz .row
    sub ebx, PITCH * 16
    ret
write_pixels:
    mov edx, 16
.row:
    xor ecx, ecx
.column:
    mov ax, [si]
    mov [fs:ebx + ecx], ax
    add si, 2
    add ecx, 2
    cmp ecx, 32
    jne .column
    add ebx, PITCH
    dec edx
    jnz .row
    sub ebx, PITCH * 16
    ret
all_equal:
    mov cx, 256
.loop:
    cmp [si], dx
    jne .done
    add si, 2
    loop .loop
    cmp cx, 0
.done:
    ret
wait_idle:
    mov ecx, POLL_LIMIT
.loop:
    mov eax, [fs:edi]
    test al, 1
    jz .done
    dec ecx
    jnz .loop
    stc
.done:
    ret
wait_quiescent:
    mov ecx, POLL_LIMIT
    xor edx, edx
.loop:
    mov eax, [fs:edi]
    test al, 1
    jnz .not_idle
    cmp ah, [initial_status + 1]
    jne .not_idle
    inc edx
    cmp edx, 16
    je .done
    jmp .next
.not_idle:
    xor edx, edx
.next:
    dec ecx
    jnz .loop
    stc
    ret
.done:
    clc
    ret
restore_text:
    cmp byte [mode_set], 0
    je .done
    mov ax, 3
    int 0x10
.done:
    ret
wrong_environment:
    mov dx, environment_error
    jmp fail
no_xms:
    mov dx, xms_error
    jmp fail
no_device:
    mov dx, device_error
    jmp fail
create_failed:
    mov dx, create_error
    jmp fail
write_failed:
    mov bx, [handle]
    mov ah, 0x3e
    int 0x21
io_failed:
    cmp byte [reboot_needed], 0
    jne reboot_exit
    call restore_text
    mov dx, io_error
    jmp fail
incomplete:
    mov dx, incomplete_error
fail:
    mov byte [exit_code], 1
finish:
    push dx
    call release_xms
    pop dx
    call print
    mov ah, 0x4c
    mov al, [exit_code]
    int 0x21
reboot_exit:
    call release_xms
    mov ax, 0x4c01
    int 0x21
release_xms:
    cmp byte [xms_acquired], 0
    je .done
    mov ah, 6
    call far [xms_entry]
    cmp ax, 1
    je .done
    mov dx, release_error
    call print
    mov byte [exit_code], 1
.done:
    ret
print:
    mov ah, 9
    int 0x21
    ret

intro db 'NM2093 offset probe: real DOS with HIMEM.SYS, no EMM386.',13,10
      db 'If DOS prompt does not return within 60 seconds, reboot.',13,10,'$'
success db 'Saved ', CAPTURE_NAME, '. Test completed.',13,10,'$'
environment_error db 'ERROR: use real DOS, no EMM386/Windows, text mode 03.',13,10,'$'
xms_error db 'ERROR: XMS A20 enable failed; load HIMEM.SYS.',13,10,'$'
device_error db 'ERROR: PCI device, decoding, bus master or BAR invalid.',13,10,'$'
create_error db 'ERROR: cannot create ', CAPTURE_NAME, '; it may already exist.',13,10,'$'
io_error db 'ERROR: capture write/close failed; discard ', CAPTURE_NAME, '.',13,10,'$'
release_error db 'ERROR: XMS A20 release failed; reboot.',13,10,'$'
incomplete_error db 'INCOMPLETE: capture saved; see results.',13,10,'$'
filename db CAPTURE_NAME,0
xms_entry dd 0
xms_acquired db 0
exit_code db 0
handle dw 0
pci_device dw 0
old_index db 0
old_lock db 0
old_gr11 db 0
mode_set db 0
align 4
gdtr dw gdt_end - gdt - 1
     dd 0
old_gdtr dw 0
         dd 0
gdt dq 0
    dq 0x00cf92000000ffff
gdt_end:
a20_marker db 0x59
seed times 256 dw 0x1234
source_seed:
%assign state 0x67a9e321
%rep SOURCE_SIZE
%assign state (state * 1664525 + 1013904223) & 0xffffffff
    db (state >> 24) & 0xff
%endrep
output:
    db CAPTURE_SIGNATURE
bar dd 0
initial_status dd 0xffffffff
baseline_status dd 0xffffffff
start_status dd 0xffffffff
second_start dd 0xffffffff
second_final dd 0xffffffff
second_remaining dd 0xffffffff
    dd 0xffffffff
final_status dd 0xffffffff
remaining dd 0xffffffff
a20_verified db 0
a20_first db 0
a20_second db 0
saved db 0
baseline_ok db 0
transfer_started db 0
source_saved db 0
source_verified db 0
reboot_needed db 0
transfer_complete db 0
pixels_restored db 0
source_restored db 0
second_started db 0
second_complete db 0
first_matches db 0
source_unchanged db 0
original times 256 dw 0
baseline times 256 dw 0
transferred times 256 dw 0
transferred_second times 256 dw 0
xms_before dw 0xffff
xms_after dw 0xffff
source_original times SOURCE_SIZE db 0
output_end:
restored times 256 dw 0
mode_info times 256 db 0
