; Fibers on Windows x64 for MSVC, which has no inline assembly: the same lines
; as fiber.cpp's for Clang and MinGW (see there). rbx, rbp, rdi, rsi, r12-r15
; and xmm6-xmm15 are preserved.

_TEXT SEGMENT

; void qilin_fiber_switch(void** save, void* to)
qilin_fiber_switch PROC
    push rbp
    push rbx
    push rdi
    push rsi
    push r12
    push r13
    push r14
    push r15
    sub rsp, 168
    movaps [rsp], xmm6
    movaps [rsp + 16], xmm7
    movaps [rsp + 32], xmm8
    movaps [rsp + 48], xmm9
    movaps [rsp + 64], xmm10
    movaps [rsp + 80], xmm11
    movaps [rsp + 96], xmm12
    movaps [rsp + 112], xmm13
    movaps [rsp + 128], xmm14
    movaps [rsp + 144], xmm15
    mov [rcx], rsp
    mov rsp, rdx
    movaps xmm6, [rsp]
    movaps xmm7, [rsp + 16]
    movaps xmm8, [rsp + 32]
    movaps xmm9, [rsp + 48]
    movaps xmm10, [rsp + 64]
    movaps xmm11, [rsp + 80]
    movaps xmm12, [rsp + 96]
    movaps xmm13, [rsp + 112]
    movaps xmm14, [rsp + 128]
    movaps xmm15, [rsp + 144]
    add rsp, 168
    pop r15
    pop r14
    pop r13
    pop r12
    pop rsi
    pop rdi
    pop rbx
    pop rbp
    ret
qilin_fiber_switch ENDP

; A new fiber's first return lands here: Fiber::start(r12), from r13.
qilin_fiber_trampoline PROC
    mov rcx, r12
    sub rsp, 32
    call r13
    ud2
qilin_fiber_trampoline ENDP

_TEXT ENDS
END
