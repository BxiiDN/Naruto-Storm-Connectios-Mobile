# Uji float skalar SSE (aritmetika, max/min, sqrt, comiss/ucomiss, konversi) -- kode milik proyek.
    .intel_syntax noprefix
    .text
.macro MIX reg
    rol rax, 7
    xor rax, \reg
    mov r11, 0x9E3779B97F4A7C15
    imul rax, r11
.endm
.macro MIXX x                          # campur 64-bit bawah xmm
    movq r10, \x
    MIX r10
.endm
.macro FCMP                            # tangkap ZF PF CF (comiss/ucomiss) sebelum MIX
    setz byte ptr [rsp + 64]
    setp byte ptr [rsp + 65]
    setc byte ptr [rsp + 66]
    mov byte ptr [rsp + 67], 0
    mov r10d, dword ptr [rsp + 64]
    MIX r10
.endm
.macro FUNC name
    .globl \name
    .def \name; .scl 2; .type 32; .endef
    .seh_proc \name
\name:
    sub rsp, 88
    .seh_stackalloc 88
    .seh_endprologue
    mov r8, rcx
    mov r9, rdx
    xor eax, eax
.endm
.macro ENDF
    add rsp, 88
    ret
    .seh_endproc
.endm
.macro OP2 op, d, s                    # d = a ; d op= s ; campur
    movq \d, r8
    \op \d, \s
    MIXX \d
.endm

FUNC m2_fp32                           # low32(a), low32(b) sebagai float; lane atas xmm = a (cek merge)
    movd xmm1, r9d
    mov [rsp + 32], r9d
    OP2 addss, xmm2, xmm1
    OP2 subss, xmm2, xmm1
    OP2 mulss, xmm2, xmm1
    OP2 divss, xmm2, xmm1
    OP2 maxss, xmm2, xmm1
    OP2 minss, xmm2, xmm1
    OP2 sqrtss, xmm2, xmm1
    movq xmm2, r8
    mulss xmm2, dword ptr [rsp + 32]
    MIXX xmm2
    movq xmm2, r8
    divss xmm2, dword ptr [rsp + 32]
    MIXX xmm2
    movq xmm3, r9
    OP2 maxss, xmm3, xmm3
    movd xmm0, r8d
    comiss xmm0, xmm1
    FCMP
    ucomiss xmm1, xmm0
    FCMP
    comiss xmm0, dword ptr [rsp + 32]
    FCMP
    ENDF

FUNC m2_fp64
    movq xmm1, r9
    mov [rsp + 32], r9
    OP2 addsd, xmm2, xmm1
    OP2 subsd, xmm2, xmm1
    OP2 mulsd, xmm2, xmm1
    OP2 divsd, xmm2, xmm1
    OP2 maxsd, xmm2, xmm1
    OP2 minsd, xmm2, xmm1
    OP2 sqrtsd, xmm2, xmm1
    movq xmm2, r8
    addsd xmm2, qword ptr [rsp + 32]
    MIXX xmm2
    movq xmm0, r8
    comisd xmm0, xmm1
    FCMP
    ucomisd xmm1, xmm0
    FCMP
    ENDF

FUNC m2_cvt
    movq xmm4, r9                      # lane atas kotor: cvtsi2ss/cvtsd2ss harus mempertahankannya
    cvtsi2ss xmm4, r8
    MIXX xmm4
    movq xmm4, r9
    cvtsi2ss xmm4, r8d
    MIXX xmm4
    cvtsi2sd xmm5, r8
    MIXX xmm5
    cvtsi2sd xmm5, r9d
    MIXX xmm5
    movd xmm0, r8d
    cvttss2si rcx, xmm0
    MIX rcx
    cvttss2si ecx, xmm0
    MIX rcx
    cvtss2si rcx, xmm0
    MIX rcx
    cvtss2si ecx, xmm0
    MIX rcx
    movq xmm1, r9
    cvttsd2si rcx, xmm1
    MIX rcx
    cvttsd2si ecx, xmm1
    MIX rcx
    cvtsd2si rcx, xmm1
    MIX rcx
    cvtsd2si ecx, xmm1
    MIX rcx
    cvtss2sd xmm6, xmm0
    MIXX xmm6
    movq xmm7, r8
    cvtsd2ss xmm7, xmm1
    MIXX xmm7
    mov [rsp + 32], r8
    cvttss2si rcx, dword ptr [rsp + 32]
    MIX rcx
    cvtss2sd xmm6, dword ptr [rsp + 32]
    MIXX xmm6
    ENDF
