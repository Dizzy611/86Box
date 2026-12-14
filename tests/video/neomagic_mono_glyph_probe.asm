; Real-DOS NM2093 host monochrome transfers, including the Windows 7x11 case.
; nasm -f bin tests/video/neomagic_mono_glyph_probe.asm -o NMM711.COM
bits 16
cpu 386
org 0x100

%ifdef TARGETWIN
%define X 748
%define Y 581
%define CAPTURE_NAME 'NMWCOL.BIN'
%define SIGNATURE 'NMWCOL01'
%define CASES 2
%else
%define X 32
%define Y 337
%define CAPTURE_NAME 'NMM711.BIN'
%define SIGNATURE 'NMM71101'
%define CASES 8
%endif
%define PITCH 1600
%define PIXEL_OFFSET (Y * PITCH + X * 2)
%define SOURCE_OFFSET 0x10e000
%define SOURCE_SIZE 512
%define SPARSE_ROWS 31
%define SPARSE_WIDTH 16
%define SPARSE_SIZE (SPARSE_ROWS * SPARSE_WIDTH)
%define ROWS 13
%define COLUMNS 8
%define PIXELS (ROWS * COLUMNS)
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
    mov dword [fs:edi + 0x30], (ROWS << 16) | COLUMNS
    call wait_quiescent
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
    mov si, restored
    call read_pixels
    mov si, restored
    mov dx, 0x1234
    call all_equal
    jne restore_pixels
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
    mov ebp, [bar]
    add ebp, SOURCE_OFFSET + PITCH
    xor edx, edx
.save_sparse_row:
    xor ecx, ecx
.save_sparse_byte:
    mov al, [fs:ebp + ecx]
    mov [sparse_original + edx], al
    mov al, [sparse_seed + edx]
    mov [fs:ebp + ecx], al
    inc edx
    inc ecx
    cmp ecx, SPARSE_WIDTH
    jne .save_sparse_byte
    add ebp, PITCH
    cmp edx, SPARSE_SIZE
    jne .save_sparse_row
    mov byte [source_saved], 1
    xor ecx, ecx
.verify_source:
    mov al, [source_seed + ecx]
    cmp al, [fs:esi + ecx]
    jne restore_source
    inc ecx
    cmp ecx, SOURCE_SIZE
    jne .verify_source
    mov ebp, [bar]
    add ebp, SOURCE_OFFSET + PITCH
    xor edx, edx
.verify_sparse_row:
    xor ecx, ecx
.verify_sparse_byte:
    mov al, [sparse_seed + edx]
    cmp al, [fs:ebp + ecx]
    jne restore_source
    inc edx
    inc ecx
    cmp ecx, SPARSE_WIDTH
    jne .verify_sparse_byte
    add ebp, PITCH
    cmp edx, SPARSE_SIZE
    jne .verify_sparse_row
    mov byte [source_verified], 1
    mov word [fs:edi + 0x16], 0x0640
    mov word [fs:edi + 0x14], 0x0004
.next_case:
    movzx ax, byte [case_index]
    mov bx, ax
    and bx, 1
    mov dword [command_source], 0
    jz .source_ready
    mov dword [command_source], SOURCE_OFFSET
.source_ready:
    imul bx, ax, 24
    add bx, status_cases
    mov [status_ptr], bx
    imul bx, ax, PIXELS * 2
    add bx, result_cases
    mov [result_ptr], bx
    imul bx, ax, SOURCE_SIZE
    add bx, source_after_cases
    mov [source_ptr], bx
    imul bx, ax, SPARSE_SIZE
    add bx, sparse_after_cases
    mov [sparse_ptr], bx
    shr ax, 1
    imul bx, ax, 32
    add bx, case_descriptors
    mov [descriptor_ptr], bx
    mov ebx, [bar]
    add ebx, PIXEL_OFFSET
    call run_transfer
    jc timeout
    push ds
    pop es
    push edi
    mov si, source_seed
    mov di, [source_ptr]
    mov cx, SOURCE_SIZE
    repe cmpsb
    jne .source_changed
    mov si, sparse_seed
    mov di, [sparse_ptr]
    mov cx, SPARSE_SIZE
    repe cmpsb
    jne .source_changed
    pop edi
    inc byte [case_index]
    cmp byte [case_index], CASES
    jb .next_case
    jmp restore_source
.source_changed:
    pop edi
    jmp restore_source

run_transfer:
    mov si, seed
    call write_pixels
    mov si, restored
    call read_pixels
    mov si, restored
    mov dx, 0x1234
    call all_equal
    jne .failed
%ifdef TARGETWIN
    mov dword [fs:edi + 0x0c], 0
    mov dword [fs:edi + 0x10], 0x0000bdf7
%else
    mov dword [fs:edi + 0x0c], 0x0000ffff
    mov dword [fs:edi + 0x10], 0x000003ef
%endif
    mov bp, [descriptor_ptr]
    mov eax, [bp + 4]
    mov [fs:edi + 0x18], eax
    mov eax, [bp + 8]
    mov [fs:edi + 0x1c], eax
    mov dword [fs:edi + 0x04], 0x660c0ec4
    mov dword [fs:edi + 0x20], 0
    mov eax, [command_source]
    mov [fs:edi + 0x24], eax
    mov dword [fs:edi + 0x2c], ((Y + 1) << 16) | (X + 1)
    mov eax, [bp]
    mov [fs:edi + 0x30], eax
    inc byte [transfer_started]
    mov si, [status_ptr]
    mov ecx, POLL_LIMIT
.wait_active:
    mov eax, [fs:edi]
    mov [si], eax
    test al, 1
    jnz .active
    dec ecx
    jnz .wait_active
    jmp .failed
.active:
    mov ebp, [bar]
    add ebp, 0x300000
    mov bx, [descriptor_ptr]
    mov eax, [bx + 12]
    mov [fs:ebp], eax
    mov eax, [fs:edi]
    mov [si + 4], eax
    test al, 1
    jz .failed
    mov eax, [bx + 16]
    mov [fs:ebp + 4], eax
    mov eax, [fs:edi]
    mov [si + 8], eax
    cmp dword [bx + 24], 2
    je .finished_writes
    test al, 1
    jz .failed
    mov eax, [bx + 20]
    mov [fs:ebp + 8], eax
    mov eax, [fs:edi]
    mov [si + 12], eax
    cmp dword [bx + 24], 4
    jne .finished_writes
    test al, 1
    jz .failed
    mov eax, [bx + 28]
    mov [fs:ebp + 12], eax
    mov eax, [fs:edi]
    mov [si + 12], eax
.finished_writes:
    call wait_quiescent
    mov [si + 16], eax
    mov [si + 20], ecx
    jc .failed
    mov ebx, [bar]
    add ebx, PIXEL_OFFSET
    mov si, [result_ptr]
    call read_pixels
    mov esi, [bar]
    add esi, SOURCE_OFFSET
    movzx ebp, word [source_ptr]
    xor ecx, ecx
.capture_source:
    mov al, [fs:esi + ecx]
    mov [ds:ebp + ecx], al
    inc ecx
    cmp ecx, SOURCE_SIZE
    jne .capture_source
    mov ebp, [bar]
    add ebp, SOURCE_OFFSET + PITCH
    movzx esi, word [sparse_ptr]
    xor edx, edx
.capture_sparse_row:
    xor ecx, ecx
.capture_sparse_byte:
    mov al, [fs:ebp + ecx]
    mov [esi + edx], al
    inc edx
    inc ecx
    cmp ecx, SPARSE_WIDTH
    jne .capture_sparse_byte
    add ebp, PITCH
    cmp edx, SPARSE_SIZE
    jne .capture_sparse_row
    inc byte [transfer_complete]
    clc
    ret
.failed:
    stc
    ret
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
    mov ebp, [bar]
    add ebp, SOURCE_OFFSET + PITCH
    xor edx, edx
.restore_sparse_row:
    xor ecx, ecx
.restore_sparse_byte:
    mov al, [sparse_original + edx]
    mov [fs:ebp + ecx], al
    inc edx
    inc ecx
    cmp ecx, SPARSE_WIDTH
    jne .restore_sparse_byte
    add ebp, PITCH
    cmp edx, SPARSE_SIZE
    jne .restore_sparse_row
    xor ecx, ecx
.check_source:
    mov al, [source_original + ecx]
    cmp al, [fs:esi + ecx]
    jne restore_pixels
    inc ecx
    cmp ecx, SOURCE_SIZE
    jne .check_source
    mov ebp, [bar]
    add ebp, SOURCE_OFFSET + PITCH
    xor edx, edx
.check_sparse_row:
    xor ecx, ecx
.check_sparse_byte:
    mov al, [sparse_original + edx]
    cmp al, [fs:ebp + ecx]
    jne restore_pixels
    inc edx
    inc ecx
    cmp ecx, SPARSE_WIDTH
    jne .check_sparse_byte
    add ebp, PITCH
    cmp edx, SPARSE_SIZE
    jne .check_sparse_row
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
    mov cx, PIXELS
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
    cmp byte [transfer_complete], CASES
    jne incomplete
    cmp byte [pixels_restored], 1
    jne incomplete
    cmp byte [source_restored], 1
    jne incomplete
    mov dx, success
    jmp finish

read_pixels:
    mov edx, ROWS
.row:
    xor ecx, ecx
.column:
    mov ax, [fs:ebx + ecx]
    mov [si], ax
    add si, 2
    add ecx, 2
    cmp ecx, COLUMNS * 2
    jne .column
    add ebx, PITCH
    dec edx
    jnz .row
    sub ebx, PITCH * ROWS
    ret
write_pixels:
    mov edx, ROWS
.row:
    xor ecx, ecx
.column:
    mov ax, [si]
    mov [fs:ebx + ecx], ax
    add si, 2
    add ecx, 2
    cmp ecx, COLUMNS * 2
    jne .column
    add ebx, PITCH
    dec edx
    jnz .row
    sub ebx, PITCH * ROWS
    ret
all_equal:
    mov cx, PIXELS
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

intro db 'NM2093 host transfer probe: real DOS with HIMEM.SYS, no EMM386.',13,10
      db 'If DOS prompt does not return within 60 seconds, reboot.',13,10,'$'
success db 'Saved ', CAPTURE_NAME, '. Reboot now before using the system.',13,10,'$'
environment_error db 'ERROR: use real DOS, no EMM386/Windows, text mode 03.',13,10,'$'
xms_error db 'ERROR: XMS A20 enable failed; load HIMEM.SYS.',13,10,'$'
device_error db 'ERROR: PCI device, decoding, bus master or BAR invalid.',13,10,'$'
create_error db 'ERROR: cannot create ', CAPTURE_NAME, '; it may already exist.',13,10,'$'
io_error db 'ERROR: capture write/close failed; discard ', CAPTURE_NAME, '; reboot.',13,10,'$'
release_error db 'ERROR: XMS A20 release failed; reboot.',13,10,'$'
incomplete_error db 'INCOMPLETE: capture saved; reboot before using the system.',13,10,'$'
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
seed times PIXELS dw 0x1234
source_seed:
%assign i 0
%rep SOURCE_SIZE
    db ((i * 73 + 19) ^ (i * 11)) & 0xff
%assign i i+1
%endrep
sparse_seed:
%assign i 0
%rep SPARSE_SIZE
    db ((i * 43 + 37) ^ (i >> 2) ^ (i >> 4)) & 0xff
%assign i i+1
%endrep
case_descriptors:
%ifdef TARGETWIN
    dd (11 << 16) | 5, (578 << 16) | 737, (597 << 16) | 797
    dd 0x84780000, 0x84848484, 0x00788484, 3, 0
%else
    dd (8 << 16) | 5, ((Y - 2) << 16) | (X - 8), ((Y + 11) << 16) | (X + 29)
    dd 0x88880000, 0x68988888, 0, 2, 0
    dd (10 << 16) | 2, (Y << 16) | (X - 14), ((Y + 13) << 16) | (X + 23)
    dd 0x80800000, 0x808080c0, 0x80804080, 3, 0
    dd (11 << 16) | 1, ((Y + 1) << 16) | (X - 17), ((Y + 14) << 16) | (X + 20)
    dd 0x80800000, 0x80808080, 0x00808080, 3, 0
    dd (11 << 16) | 7, ((Y + 1) << 16) | 10, ((Y + 14) << 16) | 65
    dd 0x38c655aa, 0x82fe1ce0, 0x0000d66c, 3, 0
%endif
output:
    db SIGNATURE
bar dd 0
initial_status dd 0xffffffff
baseline_status dd 0xffffffff
status_cases times CASES * 6 dd 0xffffffff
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
original times PIXELS dw 0
baseline times PIXELS dw 0
result_cases times CASES * PIXELS dw 0
xms_before dw 0xffff
xms_after dw 0xffff
source_original times SOURCE_SIZE db 0
source_after_cases times CASES * SOURCE_SIZE db 0
sparse_original times SPARSE_SIZE db 0
sparse_after_cases times CASES * SPARSE_SIZE db 0
output_end:
case_index db 0
command_source dd 0
status_ptr dw 0
result_ptr dw 0
source_ptr dw 0
sparse_ptr dw 0
descriptor_ptr dw 0
restored times PIXELS dw 0
mode_info times 256 db 0
