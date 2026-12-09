# Idiom MSVC x64 yang ditulis tangan (meniru pola di NSUNSC.exe), kode milik proyek.
    .intel_syntax noprefix
    .text
    .globl msvc_switch
    .def msvc_switch; .scl 2; .type 32; .endef
    .seh_proc msvc_switch
msvc_switch:                          # rcx=a rdx=b -> rax
    sub rsp, 40
    .seh_stackalloc 40
    .seh_endprologue
    mov eax, ecx
    and eax, 15
    lea r8, [rip + __ImageBase]
    cmp eax, 9
    ja .Ldef
    mov ecx, dword ptr [r8 + rax*4 + .Ltab@IMGREL]
    add rcx, r8
    jmp rcx
.Lc0: lea rax, [rdx + 1]
    jmp .Lend
.Lc1: mov rax, rdx
    imul rax, rax, 3
    jmp .Lend
.Lc2: mov rax, rdx
    xor rax, 0x1234
    jmp .Lend
.Lc3: mov rax, rdx
    shl rax, 5
    jmp .Lend
.Lc4: mov rax, rdx
    not rax
    jmp .Lend
.Lc5: lea rax, [rdx + rdx*4 + 9]
    jmp .Lend
.Lc6: mov rax, rdx
    sub rax, 77
    jmp .Lend
.Lc7: mov rax, rdx
    shr rax, 7
.Ldef: mov rax, rdx
    neg rax
.Lend:
    add rsp, 40
    ret
    .p2align 2
.Ltab:
    .long .Lc0@IMGREL, .Lc1@IMGREL, .Lc2@IMGREL, .Lc3@IMGREL, .Lc4@IMGREL
    .long .Lc5@IMGREL, .Lc6@IMGREL, .Lc7@IMGREL, .Lc6@IMGREL, .Lc0@IMGREL
    .seh_endproc

    .globl msvc_switch_byte
    .def msvc_switch_byte; .scl 2; .type 32; .endef
    .seh_proc msvc_switch_byte
msvc_switch_byte:                     # tabel indeks byte + tabel RVA, basis di rbp (non-volatile)
    push rbp
    .seh_pushreg rbp
    sub rsp, 32
    .seh_stackalloc 32
    .seh_endprologue
    lea rbp, [rip + __ImageBase]
    mov rax, rcx
    and eax, 63
    cmp eax, 40
    ja .Lbdef
    cdqe
    movzx eax, byte ptr [rax + rbp + .Lbidx@IMGREL]
    mov ecx, dword ptr [rbp + rax*4 + .Lbtab@IMGREL]
    add rcx, rbp
    jmp rcx
.Lb0: lea rax, [rdx + 100]
    jmp .Lbend
.Lb1: lea rax, [rdx*8]
    jmp .Lbend
.Lb2: mov rax, rdx
    xor rax, rcx
    jmp .Lbend
.Lbdef: mov rax, rdx
.Lbend:
    add rsp, 32
    pop rbp
    ret
    .p2align 2
.Lbtab:
    .long .Lb0@IMGREL, .Lb1@IMGREL, .Lb2@IMGREL, .Lbdef@IMGREL
.Lbidx:
    .byte 0,1,2,3,0,0,1,1,2,2,3,3,0,1,2,3,3,2,1,0,0,0,0,1,1,1,2,2,2,3,3,3,0,1,0,1,2,1,2,3,1
    .seh_endproc

    .globl msvc_import_ptr
    .def msvc_import_ptr; .scl 2; .type 32; .endef
    .seh_proc msvc_import_ptr
msvc_import_ptr:                      # pointer impor dimuat dari IAT lalu dipanggil lewat register
    sub rsp, 40
    .seh_stackalloc 40
    .seh_endprologue
    mov rax, qword ptr [rip + __imp_ext_mix]
    call rax
    mov rcx, rax
    mov rdx, rax
    call qword ptr [rip + __imp_ext_mix]
    add rsp, 40
    ret
    .seh_endproc
