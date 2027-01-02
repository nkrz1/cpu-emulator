; Native call helper for the x64 differential fuzzer.
; void native_capture_call(void* fn, capture* out, uint64_t init_rflags)
;   (Windows x64 ABI: rcx=fn, rdx=out, r8=init_rflags)
;
; Loads known initial values in rax..r15 (except rsp), sets flags to
; init_rflags, calls fn, then stores rax, rcx, rdx, rbx, rbp, rsi, rdi, r8..r15
; and rflags into out. capture layout:
;   uint64_t gpr[16];  ; index 0=rax 1=rcx 2=rdx 3=rbx 4=rsp 5=rbp 6=rsi 7=rdi 8..15=r8..r15
;   uint64_t rflags;   ; offset 0x80
; gpr[4] (rsp) is not written.

.CODE
PUBLIC native_capture_call

native_capture_call PROC
    push rbx
    push rbp
    push rdi
    push rsi
    push r12
    push r13
    push r14
    push r15
    sub rsp, 0B8h

    mov [rsp+0A8h], rcx
    mov [rsp+0A0h], rdx
    mov [rsp+0B0h], r8

    mov rax, [rsp+0B0h]
    push rax
    popfq

    mov rax, 1111111111111111h
    mov rcx, 2222222222222222h
    mov rdx, 3333333333333333h
    mov rbx, 4444444444444444h
    mov rbp, 7777777777777777h
    mov rsi, 5555555555555555h
    mov rdi, 6666666666666666h
    mov r8,  0123456789ABCDEFh
    mov r9,  0FEDCBA987654321h
    mov r10, 1111222233334444h
    mov r11, 5555666677778888h
    mov r12, 9999AAAABBBBCCCCh
    mov r13, 0DDDDEEEEFFFF0000h
    mov r14, 0A0B0C0D0E0F0102h
    mov r15, 0F1E2D3C4B5A6978h

    call qword ptr [rsp+0A8h]

    pushfq
    pop qword ptr [rsp+98h]

    mov [rsp+20h], rax
    mov [rsp+28h], rcx
    mov [rsp+30h], rdx
    mov [rsp+38h], rbx
    mov [rsp+40h], rbp
    mov [rsp+48h], rsi
    mov [rsp+50h], rdi
    mov [rsp+58h], r8
    mov [rsp+60h], r9
    mov [rsp+68h], r10
    mov [rsp+70h], r11
    mov [rsp+78h], r12
    mov [rsp+80h], r13
    mov [rsp+88h], r14
    mov [rsp+90h], r15

    mov rcx, [rsp+0A0h]
    mov rax, [rsp+20h]
    mov [rcx+00h], rax
    mov rax, [rsp+28h]
    mov [rcx+08h], rax
    mov rax, [rsp+30h]
    mov [rcx+10h], rax
    mov rax, [rsp+38h]
    mov [rcx+18h], rax
    mov rax, [rsp+40h]
    mov [rcx+28h], rax
    mov rax, [rsp+48h]
    mov [rcx+30h], rax
    mov rax, [rsp+50h]
    mov [rcx+38h], rax
    mov rax, [rsp+58h]
    mov [rcx+40h], rax
    mov rax, [rsp+60h]
    mov [rcx+48h], rax
    mov rax, [rsp+68h]
    mov [rcx+50h], rax
    mov rax, [rsp+70h]
    mov [rcx+58h], rax
    mov rax, [rsp+78h]
    mov [rcx+60h], rax
    mov rax, [rsp+80h]
    mov [rcx+68h], rax
    mov rax, [rsp+88h]
    mov [rcx+70h], rax
    mov rax, [rsp+90h]
    mov [rcx+78h], rax
    mov rax, [rsp+98h]
    mov [rcx+80h], rax

    add rsp, 0B8h
    pop r15
    pop r14
    pop r13
    pop r12
    pop rsi
    pop rdi
    pop rbp
    pop rbx
    ret
native_capture_call ENDP

END
