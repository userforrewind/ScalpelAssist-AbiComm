option casemap:none
public entry, flag, instruction_count, captured_gs, captured_source, captured_context
public result_ptr, compile_target, original_target, code_object, source_wrapper, source_header
public code_value, out_value, code_value_vtable, call_target, payload, payload_size
.code
entry proc
    sub rsp, 098h
    mov qword ptr [rsp+040h], rcx
    mov qword ptr [rsp+048h], rdx
    mov qword ptr [rsp+050h], r8
    mov qword ptr [rsp+058h], r9
    mov rax, qword ptr [rdx+0298h]
    test rax, rax
    je forward
    mov rax, qword ptr [r8+8]
    test rax, rax
    je forward
    lea r10, flag
    mov eax, 1
    xchg dword ptr [r10], eax
    test eax, eax
    jne forward

    mov rdx, qword ptr [rsp+048h]
    mov qword ptr [captured_gs], rdx
    mov rax, qword ptr [rdx+0270h]
    mov qword ptr [captured_source], rax
    mov rax, qword ptr [rdx+0298h]
    mov qword ptr [captured_context], rax
    lea rax, source_header
    mov qword ptr [source_wrapper], rax

    lea rcx, code_object
    lea r8, source_wrapper
    mov r9, qword ptr [rdx+0270h]
    mov rax, qword ptr [compile_target]
    call rax
    mov qword ptr [result_ptr], rax
    test rax, rax
    je forward
    mov eax, dword ptr [rax+028h]
    mov dword ptr [instruction_count], eax
    test eax, eax
    je forward

    mov rax, qword ptr [result_ptr]
    lock inc dword ptr [rax+8]
    mov qword ptr [code_value+8], rax
    mov rax, qword ptr [code_value_vtable]
    mov qword ptr [code_value], rax
    lea rcx, out_value
    mov rdx, qword ptr [rsp+048h]
    lea r8, code_value
    mov r9, qword ptr [rsp+058h]
    mov rax, qword ptr [call_target]
    call rax
    mov dword ptr [flag], 2

forward:
    mov rcx, qword ptr [rsp+040h]
    mov rdx, qword ptr [rsp+048h]
    mov r8, qword ptr [rsp+050h]
    mov r9, qword ptr [rsp+058h]
    add rsp, 098h
    mov rax, qword ptr [original_target]
    jmp rax
entry endp

align 16
flag dd 0
instruction_count dd 0
captured_gs dq 0
captured_source dq 0
captured_context dq 0
result_ptr dq 0
compile_target dq 0
original_target dq 0
call_target dq 0
code_value_vtable dq 0

org 0300h
code_value dq 0, 0
org 0320h
out_value dq 0, 0

org 0400h
code_object db 088h dup(0)

org 0700h
source_wrapper dq 0
source_header dd 1000h
              dd 0
payload_size dq 0
payload db 07e0h dup(0)
end
