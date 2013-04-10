/*
 *  arch/x86/boot/compressed/aslr.S
 *
 * Support routine for Kernel Address space Layout Randomization used by both
 * the 32 and 64 bit boot code.
 *
 */
	.text

#include <asm/boot.h>
#include <asm/asm-offsets.h>
#include <asm/cpufeature.h>
#include <asm/processor-flags.h>
#include <asm/e820.h>

#ifdef CONFIG_RANDOMIZE_BASE

	.globl	select_aslr_address
	.code32

/*
 * Get the physical memory limit for the run from the physical load position of
 * the kernel. The kernel loads at LOAD_PHYSICAL_ADDR and we need to know how
 * much physical memory is available for use after that point to make sure the
 * relocated kernel will fit. Returns the limit in eax.
 */
get_physical_run_end:
	pushl	%edi
	pushl	%esi
	pushl	%ebx
	pushl	%edx
	pushl	%ecx
	movzbl	BP_e820_entries(%esi), %edi
	leal	BP_e820_map(%esi), %esi
	testl	%edi, %edi
	jz	5f
1:	cmpl	$E820_RAM, E820_type(%esi)
	jnz	4f
	movl	E820_addr(%esi), %eax
	movl	E820_addr+4(%esi), %edx
	testl	%edx, %edx /* Start address is too big for 32 bit */
	jnz	4f
	cmpl	$LOAD_PHYSICAL_ADDR, %eax
	ja	4f
	movl	E820_size(%esi), %ecx
	movl	E820_size+4(%esi), %ebx
	addl	%eax, %ecx
	adcl	%edx, %ebx
	jz	2f /* end address not beyond 32bit*/
/* For a large run set the limit as 2^32-1 */
	xorl	%ecx, %ecx
	decl	%ecx
	jmp	3f
2:	cmpl	$LOAD_PHYSICAL_ADDR, %ecx
	jb	4f
3:
#ifdef CONFIG_E820EX
/* Truncate range only if the map is after the load address*/
#if E820EX_MAP > LOAD_PHYSICAL_ADDR
	cmpl	$E820EX_MAP, %ecx
	jb	8f
	movl	$E820EX_MAP, %ecx
8:
#endif /* E820EX_MAP > LOAD_PHYSICAL_ADDR */
#endif /* CONFIG_E820EX */
	movl	%ecx, %eax
	jmp	6f

4:	addl	$E820_entry_size, %esi
	decl	%edi
	jnz	1b
5:	xorl	%eax, %eax /* Fail */
6:	popl	%ecx
	popl	%edx
	popl	%ebx
	popl	%esi
	popl	%edi
	ret

/*
 * Get a random value to be used for the ASLR kernel offset.
 * Returns the value in eax.
 */
get_aslr_offset:
	pushl	%ebx
	pushl	%edx
	pushl	%ecx
	call	find_cmdline_option
	testl	%eax, %eax
	je	4f
	/* Standard check for cpuid */
	pushfl	/* Push original flags */
	pushfl
	popl	%eax
	movl	%eax, %ebx
	xorl	$X86_EFLAGS_ID, %eax
	pushl	%eax
	popfl
	pushfl
	popl	%eax
	popfl	/* Pop original flags */
	cmpl	%eax, %ebx
	/* Say zero offset if we can't change the flag */
	movl	$0, %eax
	je	4f

	/* Check for cpuid 1 */
	cpuid
	cmpl	$0x1, %eax
	jb	4f

	movl	$0x1, %eax
	cpuid
	xor	%eax, %eax

	/* RDRAND is bit 30 */
	btl	$(X86_FEATURE_RDRAND & 31), %ecx
	jc	1f

	/* RDTSC is bit 4 */
	btl	$(X86_FEATURE_TSC & 31), %edx
	jc	3f

	/* Nothing is supported */
	jmp	4f
1:
	/*
	 * RDRAND sets carry bit on success, otherwise we should try
	 * again up to 16 times.
	 */
	movl	$0x10, %ecx
2:
	/* rdrand %eax */
	.byte	0x0f, 0xc7, 0xf0
	jc	4f
	loop	2b

	/* Fall through: if RDRAND is supported but fails, use RDTSC,
	 * which is guaranteed to be supported.
	 */
3:
	rdtsc
	/*
	 * Since this is time related get some of the least significant bits
	 * past the alignment mask
	*/
	shll	$0x0c, %eax
4:
	/* Fix the maximal offset allowed */
	andl	$CONFIG_RANDOMIZE_BASE_MAX_OFFSET-1, %eax
	popl	%ecx
	popl	%edx
	popl	%ebx
	ret

/*
 * Select the ASLR address to use. We can get called once either in 32
 * or 64 bit mode. The latter if we have a 64 bit loader.
 * Uses ebp as the input base and returns the result in eax.
 */
select_aslr_address:
	pushl	%edx
	pushl	%ebx
	pushl	%ecx
	pushl	%edi
	call	get_aslr_offset
	pushl	%eax
	call	get_physical_run_end
	movl	%eax, %edx
	popl	%eax
1:	movl	%ebp, %ebx
	addl	%eax, %ebx
	movl	BP_kernel_alignment(%esi), %edi
	cmpl	$0, %edi
	jne	2f
	movl	$CONFIG_PHYSICAL_ALIGN, %edi
2:
	decl	%edi
	addl	%edi, %ebx
	notl	%edi
	andl	%edi, %ebx
	/* Make sure we don't copy beyond run */
	leal	boot_stack_end(%ebx), %ecx
	leal	z_extract_offset(%ecx), %ecx
	cmpl	%edx, %ecx
	jb	3f
	shrl	$1, %eax /* Shink offset */
	jne	1b /* Move on if offset zero */
	mov	%ebp, %ebx
3:	movl	%ebx, %eax
	popl	%edi
	popl	%ecx
	popl	%ebx
	popl	%edx
	ret

/*
 * Find the "aslr" option if present on the command line.
 */
find_cmdline_option:

#define ASLR_STRLEN 4

	pushl	%ecx
	pushl	%edi
	xorl	%eax, %eax /* Assume we fail */
	movl	BP_cmd_line_ptr(%esi), %edi
	testl	%edi, %edi
	je	6f
	/* Calculate string length */
	leal	-1(%edi), %ecx
1:	incl	%ecx
	cmpb	$0, (%ecx)
	jne	1b
	subl	%edi, %ecx
2:	cmpl	$ASLR_STRLEN, %ecx
	jb	6f
	cmpl	$0x726c7361, (%edi) /* aslr */
	jne	4f
	/* If at the start then no beginning separator required */
	cmpl	%edi, BP_cmd_line_ptr(%esi)
	je	3f
	cmpb	$0x20, -1(%edi)
	ja	4f
	/* If at the end then no end separator required */
3:	cmpl	$ASLR_STRLEN, %ecx
	je	5f
	cmpb	$0x20, ASLR_STRLEN(%edi)
	jbe	5f
4:	incl	%edi
	decl	%ecx
	jmp	2b
5:	incl	%eax /* Sucess */
6:	popl	%edi
	popl	%ecx
	ret

#endif /* CONFIG_RANDOMIZE_BASE */

