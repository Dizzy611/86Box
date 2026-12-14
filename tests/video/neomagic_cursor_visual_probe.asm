; Real-DOS NM2093 visible cursor-plane comparison.
; nasm -f bin tests/video/neomagic_cursor_visual_probe.asm -o NMCURV.COM
bits 16
cpu 386
org 0x100

%ifdef CURSOR_ADDRESS_LATCH_TEST
%define CURSOR_ADDRESS_NEAR_TEST 1
%define CURSOR_FOURTH_STAGE 1
%endif
%ifdef CURSOR_ADDRESS_SWAP_TEST
%define CURSOR_ADDRESS_NEAR_TEST 1
%endif
%ifdef CURSOR_ADDRESS_NEAR_TEST
%define CURSOR_ADDRESS_TEST 1
%endif
%ifdef CURSOR_BACKGROUND_TEST
%define CURSOR_THIRD_STAGE 1
%endif
%ifdef CURSOR_ADDRESS_TEST
%define CURSOR_THIRD_STAGE 1
%endif
%ifdef CURSOR_EDGE_TEST
%define CURSOR_THIRD_STAGE 1
%define CURSOR_FOURTH_STAGE 1
%endif
%ifdef CURSOR_TOPLEFT_TEST
%define CURSOR_THIRD_STAGE 1
%define CURSOR_FOURTH_STAGE 1
%endif

%define PITCH 1600
%ifdef CURSOR_TOPLEFT_TEST
%define LEFT 0
%define TOP 0
%define WIDTH 128
%define HEIGHT 128
%elifdef CURSOR_EDGE_TEST
%define LEFT 672
%define TOP 472
%define WIDTH 128
%define HEIGHT 128
%else
%define LEFT 64
%define TOP 80
%define WIDTH 200
%define HEIGHT 64
%endif
%define CURSOR_IMAGE 0x11f800
%ifdef CURSOR_ADDRESS_NEAR_TEST
%define CURSOR_IMAGE2 0x11f000
%define CURSOR_IMAGE2_REG 0x00000c47
%else
%define CURSOR_IMAGE2 0x100000
%define CURSOR_IMAGE2_REG 0x00000040
%endif
%define IMAGE_SIZE 1024
%define RECT_OFFSET (TOP * PITCH + LEFT * 2)

%macro image_address 2
    mov ebx, [bar]
%ifdef CURSOR_ADDRESS_SWAP_TEST
    cmp byte [swap_images], 0
    je %%normal
    add ebx, %2
    jmp %%done
%%normal:
%endif
    add ebx, %1
%ifdef CURSOR_ADDRESS_SWAP_TEST
%%done:
%endif
%endmacro

%macro unreal 0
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
%endmacro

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
    mov ah, 5
    call far [xms_entry]
    cmp ax, 1
    jne no_xms
    mov byte [xms_acquired], 1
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
    call read_bar
    jc no_device
    mov [bar], ecx

    push cs
    pop es
    mov ax, 0x4f01
    mov cx, 0x114
    mov di, mode_info
    int 0x10
    cmp ax, 0x004f
    jne no_mode
    mov ax, [mode_info]
    and ax, 0x11
    cmp ax, 0x11
    jne no_mode
    cmp word [mode_info + 16], PITCH
    jne no_mode
    cmp word [mode_info + 18], 800
    jne no_mode
    cmp word [mode_info + 20], 600
    jne no_mode
    cmp byte [mode_info + 25], 16
    jne no_mode
    cmp byte [mode_info + 27], 6
    jne no_mode
    cmp word [mode_info + 31], 0x0b05
    jne no_mode
    cmp word [mode_info + 33], 0x0506
    jne no_mode
    cmp word [mode_info + 35], 0x0005
    jne no_mode

    xor cx, cx
    mov dx, filename
    mov ah, 0x5b
    int 0x21
    jc create_failed
    mov [handle], ax
    mov dx, ready
    call print
    xor ah, ah
    int 0x16
    mov byte [mode_set], 1
    mov ax, 0x4f02
    mov bx, 0x114
    int 0x10
    cmp ax, 0x004f
    jne write_capture
    call read_bar
    jc write_capture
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
    jne restore_graphics
    dec dx
    mov al, 0x82
    out dx, al
    inc dx
    in al, dx
    mov [old_gr82], al
    test al, 1
    jnz restore_graphics
    unreal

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
    je restore_graphics
.a20_distinct:
    mov al, [a20_first]
    cmp al, [a20_second]
    jne restore_graphics
    mov byte [a20_verified], 1
    mov edi, [bar]
    add edi, 0x200000
    mov eax, [fs:edi]
    mov [status], eax
    cmp al, 0xff
    je restore_graphics
    test al, 1
    jnz restore_graphics

    mov ebx, [bar]
    add ebx, RECT_OFFSET
    mov si, original_rect
    call read_rect
    mov ebx, [bar]
    add ebx, CURSOR_IMAGE
    xor ecx, ecx
.save_image:
    mov al, [fs:ebx + ecx]
    mov [original_image + ecx], al
    inc ecx
    cmp ecx, IMAGE_SIZE
    jne .save_image
%ifdef CURSOR_ADDRESS_TEST
    mov ebx, [bar]
    add ebx, CURSOR_IMAGE2
    xor ecx, ecx
.save_image2:
    mov al, [fs:ebx + ecx]
    mov [original_image2 + ecx], al
    inc ecx
    cmp ecx, IMAGE_SIZE
    jne .save_image2
%endif
    mov byte [saved], 1

    mov ax, 0x001f
    call paint_rect
    call write_image
%ifdef CURSOR_ADDRESS_TEST
    call write_image2
    call verify_images
    jc cleanup_cursor_locked
    mov byte [images_verified], 1
%endif
%ifdef CURSOR_EDGE_TEST
    mov dword [fs:edi + 0x104], 704
    mov dword [fs:edi + 0x108], 504
%elifdef CURSOR_TOPLEFT_TEST
    mov dword [fs:edi + 0x104], 0
    mov dword [fs:edi + 0x108], 0
%else
    mov dword [fs:edi + 0x104], 80
    mov dword [fs:edi + 0x108], 80
%endif
    mov dword [fs:edi + 0x10c], 0x0000ff00
    mov dword [fs:edi + 0x110], 0x000000ff
%ifdef CURSOR_ADDRESS_LATCH_TEST
    mov dword [fs:edi + 0x114], CURSOR_IMAGE2_REG
%else
    mov dword [fs:edi + 0x114], 0x00000e47
%endif
    mov dword [fs:edi + 0x100], 1
%ifdef CURSOR_ADDRESS_SWAP_TEST
    mov dword [fs:edi + 0x114], CURSOR_IMAGE2_REG
%endif
    mov dword [active_read + 0], 0
    xor ecx, ecx
.active_read:
    mov eax, [fs:edi + ecx + 0x100]
    mov [active_read + ecx], eax
    add ecx, 4
    cmp ecx, 24
    jne .active_read
    mov dx, 0x3ce
    mov al, 0x82
    out dx, al
    inc dx
    in al, dx
    mov [active_gr82], al
    mov byte [stage1], 1
    pop fs
    popf
    xor ah, ah
    int 0x16

    pushf
    cli
    push fs
    unreal
%ifdef CURSOR_BACKGROUND_TEST
    mov ax, 0x0000
    call paint_rect
%elifdef CURSOR_ADDRESS_TEST
%ifdef CURSOR_ADDRESS_NEAR_TEST
    call verify_images
    jc cleanup_cursor_locked
    mov byte [images_stable1], 1
%endif
%ifdef CURSOR_ADDRESS_SWAP_TEST
    mov byte [swap_images], 1
    call write_image
    call write_image2
    call verify_images
    jc cleanup_cursor_locked
%else
    mov edi, [bar]
    add edi, 0x200000
%ifdef CURSOR_ADDRESS_LATCH_TEST
    mov dword [fs:edi + 0x114], 0x00000e47
%else
    mov dword [fs:edi + 0x114], CURSOR_IMAGE2_REG
%endif
%endif
%elifdef CURSOR_TOPLEFT_TEST
    mov byte [clip_x], 1
    call write_image
%elifdef CURSOR_EDGE_TEST
    mov edi, [bar]
    add edi, 0x200000
    mov dword [fs:edi + 0x104], 768
%else
    mov edi, [bar]
    add edi, 0x200000
    mov dword [fs:edi + 0x104], 160
%endif
    mov byte [stage2], 1
    pop fs
    popf
    xor ah, ah
    int 0x16

%ifdef CURSOR_THIRD_STAGE
    pushf
    cli
    push fs
    unreal
%ifdef CURSOR_BACKGROUND_TEST
    mov ax, 0xffff
    call paint_rect
%elifdef CURSOR_ADDRESS_TEST
%ifdef CURSOR_ADDRESS_NEAR_TEST
    call verify_images
    jc cleanup_cursor_locked
    mov byte [images_stable2], 1
%endif
%ifdef CURSOR_ADDRESS_SWAP_TEST
    mov byte [swap_images], 0
    call write_image
    call write_image2
    call verify_images
    jc cleanup_cursor_locked
%else
    mov edi, [bar]
    add edi, 0x200000
%ifdef CURSOR_ADDRESS_LATCH_TEST
    mov dword [fs:edi + 0x114], CURSOR_IMAGE2_REG
%else
    mov dword [fs:edi + 0x114], 0x00000e47
%endif
%endif
%elifdef CURSOR_TOPLEFT_TEST
    mov byte [clip_x], 0
    mov byte [clip_y], 1
    call write_image
%else
    mov edi, [bar]
    add edi, 0x200000
    mov dword [fs:edi + 0x104], 704
    mov dword [fs:edi + 0x108], 568
%endif
    mov byte [stage3], 1
    pop fs
    popf
    xor ah, ah
    int 0x16
%endif

%ifdef CURSOR_FOURTH_STAGE
    pushf
    cli
    push fs
    unreal
%ifdef CURSOR_ADDRESS_LATCH_TEST
    call verify_images
    jc cleanup_cursor_locked
    mov byte [images_stable3], 1
    mov edi, [bar]
    add edi, 0x200000
    mov dword [fs:edi + 0x100], 0
    mov dx, 0x3ce
    mov al, 0x82
    out dx, al
    inc dx
    in al, dx
    mov [disabled_gr82], al
    test al, 1
    jnz cleanup_cursor_locked
    mov dword [fs:edi + 0x114], 0x00000e47
    mov dword [fs:edi + 0x114], CURSOR_IMAGE2_REG
    mov dword [fs:edi + 0x100], 1
    in al, dx
    mov [reenabled_gr82], al
    test al, 1
    jz cleanup_cursor_locked
%elifdef CURSOR_TOPLEFT_TEST
    mov byte [clip_x], 1
    call write_image
%else
    mov edi, [bar]
    add edi, 0x200000
    mov dword [fs:edi + 0x104], 768
%endif
    mov byte [stage4], 1
    pop fs
    popf
    xor ah, ah
    int 0x16
%endif

%ifdef CURSOR_ADDRESS_NEAR_TEST
    pushf
    cli
    push fs
    unreal
    call verify_images
    jc cleanup_cursor_locked
%ifdef CURSOR_ADDRESS_LATCH_TEST
    mov byte [images_stable4], 1
%else
    mov byte [images_stable3], 1
%endif
    pop fs
    popf
%endif

cleanup_cursor:
    pushf
    cli
    push fs
    unreal
cleanup_cursor_locked:
    mov dx, 0x3ce
    mov al, 0x82
    out dx, al
    inc dx
    xor al, al
    out dx, al
    mov ebx, [bar]
    add ebx, CURSOR_IMAGE
    xor ecx, ecx
.restore_image:
    mov al, [original_image + ecx]
    mov [fs:ebx + ecx], al
    inc ecx
    cmp ecx, IMAGE_SIZE
    jne .restore_image
    xor ecx, ecx
.verify_image:
    mov al, [original_image + ecx]
    cmp [fs:ebx + ecx], al
    jne .image2
    inc ecx
    cmp ecx, IMAGE_SIZE
    jne .verify_image
    mov byte [image_restored], 1
.image2:
%ifdef CURSOR_ADDRESS_TEST
    mov ebx, [bar]
    add ebx, CURSOR_IMAGE2
    xor ecx, ecx
.restore_image2:
    mov al, [original_image2 + ecx]
    mov [fs:ebx + ecx], al
    inc ecx
    cmp ecx, IMAGE_SIZE
    jne .restore_image2
    xor ecx, ecx
.verify_image2:
    mov al, [original_image2 + ecx]
    cmp [fs:ebx + ecx], al
    jne .restore_rect
    inc ecx
    cmp ecx, IMAGE_SIZE
    jne .verify_image2
    mov byte [image2_restored], 1
%endif
.restore_rect:
    mov ebx, [bar]
    add ebx, RECT_OFFSET
    mov si, original_rect
    call write_rect
    mov si, original_rect
    call compare_rect
    jne restore_graphics
    mov byte [rect_restored], 1
restore_graphics:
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
    cmp byte [mode_set], 0
    je .text_ready
    mov ax, 3
    int 0x10
.text_ready:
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
    cmp byte [stage2], 1
    jne incomplete
%ifdef CURSOR_ADDRESS_TEST
    cmp byte [images_verified], 1
    jne incomplete
    cmp byte [image2_restored], 1
    jne incomplete
%endif
%ifdef CURSOR_ADDRESS_NEAR_TEST
    cmp byte [images_stable1], 1
    jne incomplete
    cmp byte [images_stable2], 1
    jne incomplete
    cmp byte [images_stable3], 1
    jne incomplete
%endif
%ifdef CURSOR_ADDRESS_LATCH_TEST
    cmp byte [images_stable4], 1
    jne incomplete
%endif
%ifdef CURSOR_THIRD_STAGE
    cmp byte [stage3], 1
    jne incomplete
%endif
%ifdef CURSOR_FOURTH_STAGE
    cmp byte [stage4], 1
    jne incomplete
%endif
    cmp byte [image_restored], 1
    jne incomplete
    cmp byte [rect_restored], 1
    jne incomplete
    mov dx, success
    jmp finish

read_bar:
    mov bx, [pci_device]
    mov ax, 0xb109
    mov di, 4
    int 0x1a
    jc .failed
    cmp ah, 0
    jne .failed
    test cx, 2
    jz .failed
    mov bx, [pci_device]
    mov ax, 0xb10a
    mov di, 0x10
    int 0x1a
    jc .failed
    cmp ah, 0
    jne .failed
    test ecx, 7
    jnz .failed
    test ecx, 0x003ffff0
    jnz .failed
    and ecx, 0xffc00000
    jz .failed
    cmp ecx, 0xffc00000
    je .failed
    clc
    ret
.failed:
    stc
    ret
%ifdef CURSOR_ADDRESS_TEST
write_image2:
    image_address CURSOR_IMAGE2, CURSOR_IMAGE
    xor ecx, ecx
.row:
    mov eax, 0xffff0000
    test ecx, 16 * 16
    jz .ready
    not eax
.ready:
    mov [fs:ebx + ecx], eax
    mov [fs:ebx + ecx + 4], eax
    mov dword [fs:ebx + ecx + 8], 0xffffffff
    mov dword [fs:ebx + ecx + 12], 0xffffffff
    add ecx, 16
    cmp ecx, IMAGE_SIZE
    jne .row
    ret
verify_images:
    image_address CURSOR_IMAGE, CURSOR_IMAGE2
    xor ecx, ecx
.first:
    cmp dword [fs:ebx + ecx], 0
    jne .failed
    cmp dword [fs:ebx + ecx + 4], 0xffffffff
    jne .failed
    xor eax, eax
    cmp ecx, 32 * 16
    jb .first_ready
    dec eax
.first_ready:
    cmp [fs:ebx + ecx + 8], eax
    jne .failed
    cmp [fs:ebx + ecx + 12], eax
    jne .failed
    add ecx, 16
    cmp ecx, IMAGE_SIZE
    jne .first
    image_address CURSOR_IMAGE2, CURSOR_IMAGE
    xor ecx, ecx
.second:
    mov eax, 0xffff0000
    test ecx, 16 * 16
    jz .second_ready
    not eax
.second_ready:
    cmp [fs:ebx + ecx], eax
    jne .failed
    cmp [fs:ebx + ecx + 4], eax
    jne .failed
    cmp dword [fs:ebx + ecx + 8], 0xffffffff
    jne .failed
    cmp dword [fs:ebx + ecx + 12], 0xffffffff
    jne .failed
    add ecx, 16
    cmp ecx, IMAGE_SIZE
    jne .second
    clc
    ret
.failed:
    stc
    ret
%endif
write_image:
    image_address CURSOR_IMAGE, CURSOR_IMAGE2
    xor ecx, ecx
.row:
%ifdef CURSOR_TOPLEFT_TEST
    mov edx, ecx
    shr edx, 4
    cmp byte [clip_y], 0
    je .row_ready
    add edx, 16
.row_ready:
    cmp edx, 64
    jae .transparent
    mov eax, 0xffff0000
    test edx, 16
    jz .phase_ready
    not eax
.phase_ready:
    cmp byte [clip_x], 0
    je .x_ready
    not eax
.x_ready:
    mov [fs:ebx + ecx], eax
    mov [fs:ebx + ecx + 4], eax
    mov dword [fs:ebx + ecx + 8], 0xffffffff
    mov dword [fs:ebx + ecx + 12], 0xffffffff
    cmp byte [clip_x], 0
    je .next
    and dword [fs:ebx + ecx + 4], 0x0000ffff
    mov dword [fs:ebx + ecx + 12], 0x0000ffff
    jmp .next
.transparent:
    mov dword [fs:ebx + ecx], 0
    mov dword [fs:ebx + ecx + 4], 0
    mov dword [fs:ebx + ecx + 8], 0
    mov dword [fs:ebx + ecx + 12], 0
%elifdef CURSOR_EDGE_TEST
    mov eax, 0xffff0000
    test ecx, 16 * 16
    jz .edge_mask_ready
    not eax
.edge_mask_ready:
    mov [fs:ebx + ecx], eax
    mov [fs:ebx + ecx + 4], eax
    mov dword [fs:ebx + ecx + 8], 0xffffffff
    mov dword [fs:ebx + ecx + 12], 0xffffffff
%else
    mov dword [fs:ebx + ecx], 0
    mov dword [fs:ebx + ecx + 4], 0xffffffff
    xor eax, eax
    cmp ecx, 32 * 16
    jb .mask_ready
    mov eax, 0xffffffff
.mask_ready:
    mov [fs:ebx + ecx + 8], eax
    mov [fs:ebx + ecx + 12], eax
%endif
.next:
    add ecx, 16
    cmp ecx, IMAGE_SIZE
    jne .row
    ret
paint_rect:
    mov ebx, [bar]
    add ebx, RECT_OFFSET
    mov edx, HEIGHT
.row:
    xor ecx, ecx
.pixel:
    mov [fs:ebx + ecx], ax
    add ecx, 2
    cmp ecx, WIDTH * 2
    jne .pixel
    add ebx, PITCH
    dec edx
    jnz .row
    ret
read_rect:
    mov edx, HEIGHT
.row:
    xor ecx, ecx
.pixel:
    mov ax, [fs:ebx + ecx]
    mov [si], ax
    add si, 2
    add ecx, 2
    cmp ecx, WIDTH * 2
    jne .pixel
    add ebx, PITCH
    dec edx
    jnz .row
    sub ebx, HEIGHT * PITCH
    ret
write_rect:
    mov edx, HEIGHT
.row:
    xor ecx, ecx
.pixel:
    mov ax, [si]
    mov [fs:ebx + ecx], ax
    add si, 2
    add ecx, 2
    cmp ecx, WIDTH * 2
    jne .pixel
    add ebx, PITCH
    dec edx
    jnz .row
    sub ebx, HEIGHT * PITCH
    ret
compare_rect:
    mov edx, HEIGHT
.row:
    xor ecx, ecx
.pixel:
    mov ax, [si]
    cmp [fs:ebx + ecx], ax
    jne .done
    add si, 2
    add ecx, 2
    cmp ecx, WIDTH * 2
    jne .pixel
    add ebx, PITCH
    dec edx
    jnz .row
.done:
    ret
write_failed:
    mov bx, [handle]
    mov ah, 0x3e
    int 0x21
io_failed:
    mov dx, io_error
    jmp fail
wrong_environment:
    mov dx, environment_error
    jmp fail
no_xms:
    mov dx, xms_error
    jmp fail
no_device:
    mov dx, device_error
    jmp fail
no_mode:
    mov dx, mode_error
    jmp fail
create_failed:
    mov dx, create_error
    jmp fail
incomplete:
    mov dx, incomplete_error
fail:
    mov byte [exit_code], 1
finish:
    push dx
    cmp byte [xms_acquired], 0
    je .released
    mov ah, 6
    call far [xms_entry]
    cmp ax, 1
    je .released
    mov dx, release_error
    call print
    mov byte [exit_code], 1
.released:
    pop dx
    call print
    mov ah, 0x4c
    mov al, [exit_code]
    int 0x21
print:
    mov ah, 9
    int 0x21
    ret

intro db 'NM2093 cursor visual test: real DOS, HIMEM, no EMM386.',13,10
      db 'The screen will change modes. Reboot after this test.',13,10
%ifdef CURSOR_BACKGROUND_TEST
      db 'Observe blue, black, white stages; press a key after each.',13,10,'$'
%elifdef CURSOR_ADDRESS_LATCH_TEST
      db 'Observe four cursor images; press a key after each.',13,10,'$'
%elifdef CURSOR_ADDRESS_SWAP_TEST
      db 'Observe three cursor images; press a key after each.',13,10,'$'
%elifdef CURSOR_ADDRESS_NEAR_TEST
      db 'Observe three cursor images; press a key after each.',13,10,'$'
%elifdef CURSOR_ADDRESS_TEST
      db 'Observe three cursor images; press a key after each.',13,10,'$'
%elifdef CURSOR_TOPLEFT_TEST
      db 'Observe four top-left cursor stages; press a key after each.',13,10,'$'
%elifdef CURSOR_EDGE_TEST
      db 'Observe four cursor stages; press a key after each.',13,10,'$'
%else
      db 'Take a photo at each of two stages; press a key after each.',13,10,'$'
%endif
ready db 'Press any key to start, or power off to cancel.',13,10,'$'
%ifdef CURSOR_BACKGROUND_TEST
success db 'Saved NMCURB.BIN. Reboot now before using the system.',13,10,'$'
%elifdef CURSOR_ADDRESS_LATCH_TEST
success db 'Saved NMCURL.BIN. Reboot now before using the system.',13,10,'$'
%elifdef CURSOR_ADDRESS_SWAP_TEST
success db 'Saved NMCURS.BIN. Reboot now before using the system.',13,10,'$'
%elifdef CURSOR_ADDRESS_NEAR_TEST
success db 'Saved NMCURC.BIN. Reboot now before using the system.',13,10,'$'
%elifdef CURSOR_ADDRESS_TEST
success db 'Saved NMCURA.BIN. Reboot now before using the system.',13,10,'$'
%elifdef CURSOR_TOPLEFT_TEST
success db 'Saved NMCURT.BIN. Reboot now before using the system.',13,10,'$'
%elifdef CURSOR_EDGE_TEST
success db 'Saved NMCURE.BIN. Reboot now before using the system.',13,10,'$'
%else
success db 'Saved NMCURV.BIN. Reboot now before using the system.',13,10,'$'
%endif
environment_error db 'ERROR: use real DOS mode 03, no EMM386 or Windows DOS box.',13,10,'$'
xms_error db 'ERROR: XMS A20 enable failed; load HIMEM.SYS.',13,10,'$'
device_error db 'ERROR: PCI device, memory decoding or BAR invalid.',13,10,'$'
mode_error db 'ERROR: VBE 800x600 RGB565 mode unavailable.',13,10,'$'
%ifdef CURSOR_BACKGROUND_TEST
create_error db 'ERROR: cannot create NMCURB.BIN; it may already exist.',13,10,'$'
io_error db 'ERROR: capture write/close failed; save capture and reboot.',13,10,'$'
%elifdef CURSOR_ADDRESS_LATCH_TEST
create_error db 'ERROR: cannot create NMCURL.BIN; it may already exist.',13,10,'$'
io_error db 'ERROR: capture write/close failed; save capture and reboot.',13,10,'$'
%elifdef CURSOR_ADDRESS_SWAP_TEST
create_error db 'ERROR: cannot create NMCURS.BIN; it may already exist.',13,10,'$'
io_error db 'ERROR: capture write/close failed; save capture and reboot.',13,10,'$'
%elifdef CURSOR_ADDRESS_NEAR_TEST
create_error db 'ERROR: cannot create NMCURC.BIN; it may already exist.',13,10,'$'
io_error db 'ERROR: capture write/close failed; save capture and reboot.',13,10,'$'
%elifdef CURSOR_ADDRESS_TEST
create_error db 'ERROR: cannot create NMCURA.BIN; it may already exist.',13,10,'$'
io_error db 'ERROR: capture write/close failed; save capture and reboot.',13,10,'$'
%elifdef CURSOR_TOPLEFT_TEST
create_error db 'ERROR: cannot create NMCURT.BIN; it may already exist.',13,10,'$'
io_error db 'ERROR: capture write/close failed; save capture and reboot.',13,10,'$'
%elifdef CURSOR_EDGE_TEST
create_error db 'ERROR: cannot create NMCURE.BIN; it may already exist.',13,10,'$'
io_error db 'ERROR: capture write/close failed; save capture and reboot.',13,10,'$'
%else
create_error db 'ERROR: cannot create NMCURV.BIN; it may already exist.',13,10,'$'
io_error db 'ERROR: capture write/close failed; discard NMCURV.BIN; reboot.',13,10,'$'
%endif
incomplete_error db 'INCOMPLETE: save capture and reboot before using system.',13,10,'$'
release_error db 'ERROR: XMS A20 release failed; reboot.',13,10,'$'
%ifdef CURSOR_BACKGROUND_TEST
filename db 'NMCURB.BIN',0
%elifdef CURSOR_ADDRESS_LATCH_TEST
filename db 'NMCURL.BIN',0
%elifdef CURSOR_ADDRESS_SWAP_TEST
filename db 'NMCURS.BIN',0
%elifdef CURSOR_ADDRESS_NEAR_TEST
filename db 'NMCURC.BIN',0
%elifdef CURSOR_ADDRESS_TEST
filename db 'NMCURA.BIN',0
%elifdef CURSOR_TOPLEFT_TEST
filename db 'NMCURT.BIN',0
%elifdef CURSOR_EDGE_TEST
filename db 'NMCURE.BIN',0
%else
filename db 'NMCURV.BIN',0
%endif
xms_entry dd 0
xms_acquired db 0
exit_code db 0
mode_set db 0
handle dw 0
pci_device dw 0
a20_marker db 0
%ifdef CURSOR_ADDRESS_SWAP_TEST
swap_images db 0
%endif
%ifdef CURSOR_TOPLEFT_TEST
clip_x db 0
clip_y db 0
%endif
align 8
gdt dq 0
    dq 0x00cf92000000ffff
gdtr dw 15
    dd 0
old_gdtr times 6 db 0
output:
%ifdef CURSOR_BACKGROUND_TEST
    db 'NMCUB001'
%elifdef CURSOR_ADDRESS_LATCH_TEST
    db 'NMCUL001'
%elifdef CURSOR_ADDRESS_SWAP_TEST
    db 'NMCUS001'
%elifdef CURSOR_ADDRESS_NEAR_TEST
    db 'NMCUC001'
%elifdef CURSOR_ADDRESS_TEST
    db 'NMCUA001'
%elifdef CURSOR_TOPLEFT_TEST
    db 'NMCUT001'
%elifdef CURSOR_EDGE_TEST
    db 'NMCUE001'
%else
    db 'NMCUV001'
%endif
bar dd 0
status dd 0xffffffff
old_index db 0
old_lock db 0
old_gr11 db 0
old_gr82 db 0
active_gr82 db 0xff
a20_first db 0
a20_second db 0
a20_verified db 0
saved db 0
%ifdef CURSOR_ADDRESS_TEST
images_verified db 0
%endif
stage1 db 0
stage2 db 0
%ifdef CURSOR_THIRD_STAGE
stage3 db 0
%endif
%ifdef CURSOR_FOURTH_STAGE
stage4 db 0
%endif
%ifdef CURSOR_ADDRESS_NEAR_TEST
images_stable1 db 0
images_stable2 db 0
images_stable3 db 0
%endif
%ifdef CURSOR_ADDRESS_LATCH_TEST
images_stable4 db 0
disabled_gr82 db 0xff
reenabled_gr82 db 0
%endif
image_restored db 0
%ifdef CURSOR_ADDRESS_TEST
image2_restored db 0
%endif
rect_restored db 0
active_read times 24 db 0xff
output_end:
mode_info times 256 db 0
original_image times IMAGE_SIZE db 0
%ifdef CURSOR_ADDRESS_TEST
original_image2 times IMAGE_SIZE db 0
%endif
original_rect times WIDTH * HEIGHT dw 0
