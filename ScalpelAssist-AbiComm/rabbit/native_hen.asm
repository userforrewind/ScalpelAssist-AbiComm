option casemap:none
public entry, hen_state, driver_hook_state
public micro_mode, micro_result
public micro_mapped_base, micro_mapped_entry, micro_mapped_export
public micro_exception_table, micro_exception_count
public _fltused
extern native_hen_run:proc
.code
entry proc
    sub rsp, 098h
    mov qword ptr [rsp+040h], rcx
    mov qword ptr [rsp+048h], rdx
    mov qword ptr [rsp+050h], r8
    mov qword ptr [rsp+058h], r9
    lock inc dword ptr [hen_state+96]
    mov qword ptr [hen_state+104], rdx
    test rdx, rdx
    je rejected_context
    cmp qword ptr [rdx+0298h], 0
    je rejected_context
    cmp dword ptr [hen_state+92], 0
    jne forward
    lea r10, hen_state
    xor eax, eax
    mov r11d, 1
    lock cmpxchg dword ptr [r10+8], r11d
    jne forward
    lock inc dword ptr [r10+88]
    mov rcx, r10
    mov rdx, qword ptr [rsp+048h]
    call native_hen_run
    jmp forward
rejected_context:
    lock inc dword ptr [hen_state+100]
forward:
    mov rcx, qword ptr [rsp+040h]
    mov rdx, qword ptr [rsp+048h]
    mov r8, qword ptr [rsp+050h]
    mov r9, qword ptr [rsp+058h]
    add rsp, 098h
    mov rax, qword ptr [hen_state+56]
    jmp rax
entry endp

align 16
hen_state db 112 dup(0)
align 16
driver_hook_state db 96 dup(0)
align 16
micro_mode dd 0
micro_result dd 0
micro_mapped_base dq 0
micro_mapped_entry dq 0
micro_mapped_export dq 0
micro_exception_table dq 0
micro_exception_count dd 0
_fltused dd 0
end
