# Uji SSE packed, idiv, bsr/bsf, bswap, rep stos/movs -- kode milik proyek.
    .intel_syntax noprefix
    .text
.macro MIX reg
    rol rax, 7
    xor rax, \reg
    mov r11, 0x9E3779B97F4A7C15
    imul rax, r11
.endm
.macro MIXX x
    movq r10, \x
    MIX r10
    pshufd \x, \x, 0x4E
    movq r10, \x
    MIX r10
.endm
.macro FUNC name
    .globl \name
    .def \name; .scl 2; .type 32; .endef
    .seh_proc \name
\name:
    push rsi
    .seh_pushreg rsi
    push rdi
    .seh_pushreg rdi
    sub rsp, 120
    .seh_stackalloc 120
    .seh_endprologue
    mov r8, rcx
    mov r9, rdx
    xor eax, eax
.endm
.macro ENDF
    add rsp, 120
    pop rdi
    pop rsi
    ret
    .seh_endproc
.endm
.macro LOADAB                           # xmm1 = [a, b] ; xmm2 = [b^~a, a+b] (memori 16B rata di rsp+32/48)
    mov [rsp + 32], r8
    mov [rsp + 40], r9
    mov r10, r8
    not r10
    xor r10, r9
    mov [rsp + 48], r10
    lea r10, [r8 + r9]
    mov [rsp + 56], r10
    movdqu xmm1, [rsp + 32]
    movdqu xmm2, [rsp + 48]
.endm
.macro P2 op                            # reg-reg dan reg-mem128 (rata)
    movdqa xmm3, xmm1
    \op xmm3, xmm2
    MIXX xmm3
    movdqa xmm3, xmm2
    \op xmm3, [rsp + 32]
    MIXX xmm3
.endm
.macro P3 op, imm
    movdqa xmm3, xmm1
    \op xmm3, xmm2, \imm
    MIXX xmm3
.endm

FUNC m2_packed_mov
    LOADAB
    P2 unpcklps
    P2 unpckhps
    P2 unpcklpd
    P2 unpckhpd
    P2 punpcklqdq
    P2 punpckhqdq
    P2 punpckldq
    P2 punpckhdq
    movdqa xmm3, xmm1
    movlhps xmm3, xmm2
    MIXX xmm3
    movdqa xmm3, xmm1
    movhlps xmm3, xmm2
    MIXX xmm3
    movdqa xmm3, xmm1
    movhps xmm3, qword ptr [rsp + 56]
    MIXX xmm3
    movdqa xmm3, xmm1
    movlpd xmm3, qword ptr [rsp + 52]
    MIXX xmm3
    movhpd qword ptr [rsp + 64], xmm2
    mov r10, [rsp + 64]
    MIX r10
    P3 shufps, 0x1B
    P3 shufps, 0xE4
    P3 shufps, 0x72
    P3 shufpd, 1
    P3 shufpd, 2
    P3 pshufd, 0x39
    P3 pshufd, 0x00
    movdqa xmm3, xmm1
    psrldq xmm3, 3
    MIXX xmm3
    movdqa xmm3, xmm1
    psrldq xmm3, 9
    MIXX xmm3
    movdqa xmm3, xmm1
    pslldq xmm3, 5
    MIXX xmm3
    P2 paddd
    P2 psubd
    P2 paddq
    P2 psubq
    P2 pcmpeqd
    P2 pcmpgtd
    ENDF

FUNC m2_packed_fp
    LOADAB
    P2 addps
    P2 subps
    P2 mulps
    P2 divps
    P2 minps
    P2 maxps
    P2 sqrtps
    P2 addpd
    P2 subpd
    P2 mulpd
    P2 divpd
    P2 minpd
    P2 maxpd
    P2 sqrtpd
    P2 cvtdq2ps
    P2 cvtpd2ps
    movdqa xmm3, xmm2
    cvtdq2pd xmm3, xmm1
    MIXX xmm3
    movdqa xmm3, xmm2
    cvtdq2pd xmm3, qword ptr [rsp + 48]
    MIXX xmm3
    movdqa xmm3, xmm2
    cvtps2pd xmm3, xmm1
    MIXX xmm3
    movdqa xmm3, xmm2
    cvtps2pd xmm3, qword ptr [rsp + 32]
    MIXX xmm3
    ENDF

FUNC m2_int_misc
    # idiv 32/64 (pembagi dipaksa != 0 dan bukan kasus overflow)
    mov rcx, r9
    shr rcx, 1                         # pembagi positif: tanpa #DE overflow (diuji terpisah)
    or rcx, 1
    mov rax, r8
    cqo
    idiv rcx
    mov rsi, rax
    MIX rsi
    MIX rdx
    mov ecx, r9d
    shr ecx, 1
    or ecx, 3
    mov eax, r8d
    cdq
    idiv ecx
    mov esi, eax
    MIX rsi
    MIX rdx
    # bsr/bsf (0 -> tujuan tetap)
    mov rsi, 0x55
    bsr rsi, r8
    setz dl
    MIX rsi
    movzx rdx, dl
    MIX rdx
    mov esi, 0x77
    bsf esi, r9d
    setz dl
    MIX rsi
    movzx rdx, dl
    MIX rdx
    mov rsi, r8
    bswap rsi
    MIX rsi
    mov esi, r9d
    bswap esi
    MIX rsi
    # rep stosb/stosq/movsb (area dinolkan dulu: tidak membaca stack yang belum diinisialisasi)
    xor r10d, r10d
    mov [rsp + 32], r10
    mov [rsp + 40], r10
    mov [rsp + 48], r10
    mov [rsp + 56], r10
    mov [rsp + 64], r10
    mov [rsp + 72], r10
    mov [rsp + 80], r10
    mov [rsp + 88], r10
    mov [rsp + 96], r10
    mov [rsp + 104], r10
    mov [rsp + 112], r10
    lea rdi, [rsp + 32]
    mov r10, rax
    mov rax, r8
    mov ecx, r9d
    and ecx, 7
    rep stosq
    mov rax, r9
    lea rdi, [rsp + 96]
    mov ecx, r8d
    and ecx, 15
    rep stosb
    lea rsi, [rsp + 32]
    lea rdi, [rsp + 40]
    mov ecx, r9d
    and ecx, 31
    rep movsb
    mov rax, r10
    mov r10, [rsp + 32]
    MIX r10
    mov r10, [rsp + 48]
    MIX r10
    mov r10, [rsp + 64]
    MIX r10
    mov r10, [rsp + 96]
    MIX r10
    MIX rcx
    lea r10, [rsp + 32]
    sub rdi, r10
    MIX rdi
    ENDF
