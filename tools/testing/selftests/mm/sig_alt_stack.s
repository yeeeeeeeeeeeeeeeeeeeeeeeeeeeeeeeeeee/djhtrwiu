.section .text
.global asm_handler

asm_handler:
	xor %eax, %eax
	xor %ecx, %ecx
	xor %edx, %edx
	wrpkru
	call inner
	ret
