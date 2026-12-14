; Real-DOS NM2093 off-screen 2D fill comparison.
; nasm -f bin tests/video/neomagic_fill_probe.asm -o NMFIL2.COM
bits 16
cpu 386
org 0x100

%define X 32
%define Y 610
%define PITCH 1600
%define PIXEL_OFFSET (Y * PITCH + X * 2)
%define POLL_LIMIT 65536

start:
    push cs
    pop ds
    push cs
    pop es
    cld
    mov dx, intro
    call print

    ; Unreal mode is not safe under a protected-mode or virtual-8086 host.
    smsw ax
    test al, 1
    jnz wrong_environment
    mov ax, 0x1600
    int 0x2f
    cmp al, 0
    je .not_windows
    cmp al, 0x80
    jne wrong_environment
.not_windows:
    mov ah, 0x0f
    int 0x10
    cmp al, 3
    jne wrong_environment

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

    ; Keep interrupts disabled while FS holds a 4 GiB real-mode limit.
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

    ; Read the one-megabyte alias of our own byte without writing to it.
    xor eax, eax
    mov ax, cs
    shl eax, 4
    add eax, a20_marker + 0x100000
    mov edi, eax
    mov dl, [a20_marker]
    mov al, [fs:edi]
    mov [a20_before], al
    mov byte [a20_marker], 0xa6
    mov al, [fs:edi]
    mov [a20_first], al
    mov byte [a20_marker], 0x3c
    mov al, [fs:edi]
    mov [a20_second], al
    mov [a20_marker], dl
    mov byte [a20_test_done], 1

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
    call seed_pixels
    mov si, baseline_pixels
    call read_pixels
    mov si, baseline_pixels
    mov dx, 0x1234
    call all_equal
    jne restore_pixels
    mov dword [fs:edi + 0x0c], 0x0000f800
    mov dword [fs:edi + 0x04], 0x8b0c0e08
    mov dword [fs:edi + 0x2c], (Y << 16) | X
    mov dword [fs:edi + 0x30], (2 << 16) | 4
    mov eax, [fs:edi]
    mov [baseline_first], eax
    call wait_idle
    mov [baseline_status], eax
    mov [baseline_remaining], ecx
    jc timeout
    mov si, baseline_pixels
    call read_pixels
    mov si, baseline_pixels
    mov dx, 0xf800
    call all_equal
    jne restore_pixels
    mov byte [baseline_ok], 1

    call seed_pixels
    mov dword [fs:edi + 0x0c], 0x0000f800
    mov dword [fs:edi + 0x04], 0x620c0e08
    mov dword [fs:edi + 0x2c], (Y << 16) | X
    mov dword [fs:edi + 0x30], (2 << 16) | 4
    mov eax, [fs:edi]
    mov [windows_first], eax
    call wait_idle
    mov [windows_status], eax
    mov [windows_remaining], ecx
    jc timeout
    mov si, windows_pixels
    call read_pixels
    mov byte [windows_complete], 1
    jmp restore_pixels

timeout:
    ; An engine that remains busy may still write VRAM. Do not touch it.
    mov byte [timed_out], 1
    jmp restore
restore_pixels:
    mov si, original
    call write_pixels
    mov si, restored
    call read_pixels
    mov si, original
    mov di, restored
    mov cx, 8
    repe cmpsw
    jne restore
    mov byte [pixels_restored], 1
restore:
    ; Restore the original index, lock, mapping gate and FS even on timeout.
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
    cmp byte [timed_out], 0
    jne timeout_exit
    call restore_text
    cmp byte [saved], 0
    je incomplete
    cmp byte [baseline_ok], 0
    je incomplete
    cmp byte [windows_complete], 0
    je incomplete
    cmp byte [pixels_restored], 0
    je incomplete
    mov dx, success
    call print
    mov ax, 0x4c00
    int 0x21

read_pixels:
    xor ecx, ecx
.loop:
    mov ax, [fs:ebx + ecx]
    mov [si], ax
    add si, 2
    add ecx, 2
    cmp ecx, 8
    jne .loop
    add ebx, PITCH
    mov ax, [fs:ebx]
    mov [si], ax
    mov ax, [fs:ebx + 2]
    mov [si + 2], ax
    mov ax, [fs:ebx + 4]
    mov [si + 4], ax
    mov ax, [fs:ebx + 6]
    mov [si + 6], ax
    sub ebx, PITCH
    ret

write_pixels:
    xor ecx, ecx
.loop:
    mov ax, [si]
    mov [fs:ebx + ecx], ax
    add si, 2
    add ecx, 2
    cmp ecx, 8
    jne .loop
    add ebx, PITCH
    mov ax, [si]
    mov [fs:ebx], ax
    mov ax, [si + 2]
    mov [fs:ebx + 2], ax
    mov ax, [si + 4]
    mov [fs:ebx + 4], ax
    mov ax, [si + 6]
    mov [fs:ebx + 6], ax
    sub ebx, PITCH
    ret

seed_pixels:
    mov si, seed
    jmp write_pixels

all_equal:
    mov cx, 8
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

wrong_environment:
    mov dx, environment_error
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
    cmp byte [timed_out], 0
    jne timeout_exit
    call restore_text
    mov dx, io_error
    jmp fail
timeout_exit:
    mov ax, 0x4c01
    int 0x21
incomplete:
    mov dx, incomplete_error
fail:
    call print
    mov ax, 0x4c01
    int 0x21
print:
    mov ah, 9
    int 0x21
    ret

restore_text:
    cmp byte [mode_set], 0
    je .done
    mov ax, 3
    int 0x10
.done:
    ret

intro db 'NM2093 fill probe: real DOS only; switches to graphics mode.',13,10
      db 'If DOS prompt does not return within 60 seconds, reboot.',13,10,'$'
success db 'Saved NMFIL2.BIN. Test completed.',13,10,'$'
environment_error db 'ERROR: use real DOS, no EMM386/Windows, text mode 03.',13,10,'$'
device_error db 'ERROR: PCI device, decoding, bus master or BAR invalid.',13,10,'$'
create_error db 'ERROR: cannot create NMFIL2.BIN; it may already exist.',13,10,'$'
io_error db 'ERROR: capture write/close failed; discard NMFIL2.BIN.',13,10,'$'
incomplete_error db 'INCOMPLETE: capture saved; baseline or mapping failed.',13,10,'$'
filename db 'NMFIL2.BIN',0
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
seed times 8 dw 0x1234
output:
    db 'NMFILL03'
bar dd 0
initial_status dd 0xffffffff
baseline_first dd 0xffffffff
baseline_status dd 0xffffffff
baseline_remaining dd 0xffffffff
windows_first dd 0xffffffff
windows_status dd 0xffffffff
windows_remaining dd 0xffffffff
saved db 0
baseline_ok db 0
windows_complete db 0
timed_out db 0
pixels_restored db 0
    db 0, 0, 0
original times 8 dw 0
baseline_pixels times 8 dw 0
windows_pixels times 8 dw 0
a20_test_done db 0
a20_before db 0
a20_first db 0
a20_second db 0
output_end:
restored times 8 dw 0
mode_info times 256 db 0
