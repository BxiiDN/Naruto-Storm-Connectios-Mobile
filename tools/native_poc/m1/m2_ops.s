# Uji semantik instruksi M2 (atomik, bt*, sbb/adc, rotasi, mul, SSE move/bitwise, TLS gs:).
# Setiap fungsi: rcx=a, rdx=b -> rax = campuran hasil + flag TERDEFINISI (lewat setcc). Kode milik proyek.
    .intel_syntax noprefix
    .text
.macro MIX reg                       # rax = rol(rax,7) ^ reg ; lalu kali konstanta (mul 1-operand)
    rol rax, 7
    xor rax, \reg
    mov r11, 0x9E3779B97F4A7C15
    imul rax, r11
.endm
.macro FLAGS                          # tangkap CF ZF SF OF sekaligus (sebelum MIX mengubah flag)
    setc byte ptr [rsp + 64]
    setz byte ptr [rsp + 65]
    sets byte ptr [rsp + 66]
    seto byte ptr [rsp + 67]
    mov r10d, dword ptr [rsp + 64]
    MIX r10
.endm
.macro FUNC name
    .globl \name
    .def \name; .scl 2; .type 32; .endef
    .seh_proc \name
\name:
    push rbx
    .seh_pushreg rbx
    push rsi
    .seh_pushreg rsi
    sub rsp, 72
    .seh_stackalloc 72
    .seh_endprologue
    mov r8, rcx
    mov r9, rdx
    xor eax, eax
.endm
.macro ENDF
    add rsp, 72
    pop rsi
    pop rbx
    ret
    .seh_endproc
.endm

FUNC m2_cmpxchg                      # 64-bit gagal lalu berhasil; 32-bit dengan bit atas rax kotor
    mov [rsp + 32], r8
    mov rax, r9
    lea rcx, [r8 + 0x55]
    lock cmpxchg qword ptr [rsp + 32], rcx
    setz bl
    mov rsi, rax
    mov rax, [rsp + 32]
    lock cmpxchg qword ptr [rsp + 32], rcx
    setz r10b
    movzx ebx, bl
    movzx r10d, r10b
    shl r10d, 8
    or ebx, r10d
    xor rsi, [rsp + 32]
    mov [rsp + 40], r9d
    mov rax, 0xDEADBEEF00000000
    or rax, r8
    mov ecx, r9d
    not ecx
    cmpxchg dword ptr [rsp + 40], ecx
    FLAGS
    MIX rsi
    MIX rbx
    mov ecx, [rsp + 40]
    MIX rcx
    ENDF

FUNC m2_xchg_xadd
    mov [rsp + 32], r8
    mov rcx, r9
    xchg qword ptr [rsp + 32], rcx
    mov rbx, rcx
    mov ecx, r8d
    xchg ecx, r9d
    mov rax, rbx
    MIX rcx
    MIX r9
    mov rcx, r8
    lock xadd qword ptr [rsp + 32], rcx
    FLAGS
    MIX rcx
    mov rcx, [rsp + 32]
    MIX rcx
    mov [rsp + 40], r8w
    mov cx, r9w
    xadd word ptr [rsp + 40], cx
    FLAGS
    movzx ecx, word ptr [rsp + 40]
    MIX rcx
    ENDF

FUNC m2_bt
    mov rcx, r9
    bt r8, rcx
    setc bl
    bts r8, rcx
    setc dil
    movzx edi, dil
    shl edi, 8
    movzx ebx, bl
    or ebx, edi
    mov rsi, r8
    btr esi, ecx
    setc r10b
    movzx r10d, r10b
    btc r8w, 13
    setc r11b
    movzx r11d, r11b
    mov rax, r8
    MIX rsi
    MIX rbx
    MIX r10
    MIX r11
    # string bit di memori: buffer 32 byte di [rsp+32]..[rsp+63], offset bertanda -40..+215
    mov [rsp + 32], r8
    mov [rsp + 40], r9
    mov rcx, r8
    xor rcx, r9
    mov [rsp + 48], rcx
    mov [rsp + 56], rax
    mov [rsp + 64], r9                  # seluruh rentang string bit (rsp+35..66) terinisialisasi
    movsx rcx, r9b
    sar rcx, 0
    and rcx, 0xFF
    sub rcx, 40
    lea rsi, [rsp + 40]
    bt qword ptr [rsi], rcx
    setc bl
    bts dword ptr [rsi], ecx
    setc dil
    btc qword ptr [rsi], rcx
    setc r10b
    btr qword ptr [rsi], 63
    setc r11b
    movzx ebx, bl
    movzx edi, dil
    shl edi, 8
    or ebx, edi
    movzx r10d, r10b
    movzx r11d, r11b
    MIX rbx
    MIX r10
    MIX r11
    mov rcx, [rsp + 32]
    MIX rcx
    mov rcx, [rsp + 40]
    MIX rcx
    mov rcx, [rsp + 48]
    MIX rcx
    mov rcx, [rsp + 56]
    MIX rcx
    ENDF

FUNC m2_sbb_adc
    mov rax, r8
    add rax, r9
    mov rcx, r8
    adc rcx, r9
    mov rbx, r9
    sbb rbx, r8
    sbb esi, esi
    mov r10d, r8d
    adc r10w, r9w
    mov r11, r8
    cmp r11, r9
    sbb r11, -1
    FLAGS
    MIX rcx
    MIX rbx
    MIX rsi
    MIX r10
    MIX r11
    cmp r8, r9
    sbb eax, eax
    MIX rax
    ENDF

FUNC m2_rot
    mov rcx, r9
    mov rax, r8
    rol rax, cl
    mov rbx, r8
    ror ebx, cl
    mov rsi, r8
    rol si, cl
    mov r10, r8
    ror r10b, cl
    mov r11, r8
    rol r11, 1
    MIX rbx
    MIX rsi
    MIX r10
    MIX r11
    mov rbx, r8
    ror rbx, 63
    MIX rbx
    ENDF

FUNC m2_mul
    mov rax, r8
    mul r9
    seto bl
    setc dil
    movzx ebx, bl
    movzx edi, dil
    shl edi, 8
    or ebx, edi
    mov rsi, rdx
    mov r10, rax
    mov rax, r8
    imul r9
    seto cl
    movzx ecx, cl
    mov r11, rdx
    xor r11, rax
    mov eax, r8d
    mul r9d
    seto dil
    mov rax, r10
    MIX rsi
    MIX rbx
    MIX rcx
    MIX r11
    movzx edi, dil
    MIX rdi
    mov eax, r8d
    imul r9d
    setc cl
    movzx ecx, cl
    shl rdx, 32
    or rax, rdx
    MIX rcx
    ENDF

FUNC m2_sse
    mov [rsp + 32], r8
    mov [rsp + 40], r9
    mov rcx, r8
    not rcx
    mov [rsp + 48], rcx
    mov [rsp + 56], r9
    movaps xmm0, xmmword ptr [rsp + 32]
    movups xmm1, xmmword ptr [rsp + 40]
    movsd xmm2, qword ptr [rsp + 48]
    movss xmm3, dword ptr [rsp + 44]
    movaps xmm4, xmm0
    movsd xmm4, xmm2
    movss xmm0, xmm3
    pxor xmm1, xmm0
    andnps xmm2, xmm4
    orps xmm3, xmm1
    xorps xmm5, xmm5
    por xmm5, xmmword ptr [rsp + 48]
    movd ebx, xmm3
    movq rsi, xmm2
    movq xmm6, r8
    movd xmm7, r9d
    movq xmm6, xmm6
    pand xmm7, xmm6
    movups xmmword ptr [rsp + 32], xmm0
    movdqu xmmword ptr [rsp + 48], xmm1
    mov rax, [rsp + 32]
    mov rcx, [rsp + 40]
    MIX rcx
    mov rcx, [rsp + 48]
    MIX rcx
    mov rcx, [rsp + 56]
    MIX rcx
    MIX rbx
    MIX rsi
    movq rcx, xmm4
    MIX rcx
    movq rcx, xmm7
    MIX rcx
    movdqu xmmword ptr [rsp + 32], xmm5
    mov rcx, [rsp + 40]
    MIX rcx
    ENDF

FUNC m2_misaligned                   # movaps dengan alamat tidak sejajar: #GP di x86
    lea rcx, [rsp + 33]
    movaps xmm0, xmmword ptr [rcx]
    movq rax, xmm0
    ENDF

FUNC m2_gs                           # gs:[0x30] (TEB self), gs:[0x58] -> TLS array -> blok -> data
    mov rax, qword ptr gs:[0x30]
    mov rcx, qword ptr gs:[0x58]
    mov rcx, qword ptr [rcx]
    mov rbx, qword ptr [rcx + 8]
    xor rbx, r8
    mov [rcx + 8], rbx
    sub rax, rcx
    MIX rbx
    ENDF
