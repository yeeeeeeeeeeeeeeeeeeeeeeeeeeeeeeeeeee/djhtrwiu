// SPDX-License-Identifier: GPL-2.0
/*
 * Tests Memory Protection Keys (see Documentation/core-api/protection-keys.rst)
 *
 * There are examples in here of:
 *  * how to set protection keys on memory
 *  * how to set/clear bits in pkey registers (the pkey_value register)
 *  * how to handle SEGV_PKUERR signals and extract pkey-relevant
 *    information from the siginfo
 *
 * Things to add:
 *	make sure KSM and KSM COW breaking works
 *	prefault pages in at malloc, or not
 *	protect MPX bounds tables with protection keys?
 *	make sure VMA splitting/merging is working correctly
 *	OOMs can destroy mm->mmap (see exit_mmap()), so make sure it is immune to pkeys
 *	look for pkey "leaks" where it is still set on a VMA but "freed" back to the kernel
 *	do a plain mprotect() to a mprotect_pkey() area and make sure the pkey sticks
 *
 * Compile like this:
 *	gcc -mxsave      -o protection_keys    -O2 -g -std=gnu99 -pthread -Wall protection_keys.c -lrt -ldl -lm
 *	gcc -mxsave -m32 -o protection_keys_32 -O2 -g -std=gnu99 -pthread -Wall protection_keys.c -lrt -ldl -lm
 */
#define _GNU_SOURCE
#define __SANE_USERSPACE_TYPES__
#include <errno.h>
#include <linux/elf.h>
#include <linux/futex.h>
#include <time.h>
#include <sys/time.h>
#include <sys/syscall.h>
#include <string.h>
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <signal.h>
#include <assert.h>
#include <stdlib.h>
#include <ucontext.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ptrace.h>
#include <setjmp.h>
#include "../kselftest.h"

#define dprintf0(args...) printf(args)
#define dprintf1(args...) printf(args)
#define dprintf2(args...) printf(args)
#define dprintf3(args...) printf(args)
#define dprintf4(args...) printf(args)

#ifndef u16
#define u16 __u16
#endif

#ifndef u32
#define u32 __u32
#endif

#ifndef u64
#define u64 __u64
#endif

#include "pkey-x86.h"

#ifndef PKEY_ENFORCE_API
#define PKEY_ENFORCE_API 1
#endif

#define PKEY_MASK (PKEY_DISABLE_ACCESS | PKEY_DISABLE_WRITE)
static inline int is_pkeys_supported(void)
{
	/* check if the cpu supports pkeys */
	if (!cpu_has_pkeys()) {
		printf("SKIP: %s: no CPU support\n", __func__);
		return 0;
	}
	return 1;
}

static inline u64 set_pkey_bits(u64 reg, int pkey, u64 flags)
{
	u32 shift = pkey_bit_position(pkey);
	/* mask out bits from pkey in old value */
	reg &= ~((u64)PKEY_MASK << shift);
	/* OR in new bits for pkey */
	reg |= (flags & PKEY_MASK) << shift;
	return reg;
}

static inline u64 get_pkey_bits(u64 reg, int pkey)
{
	u32 shift = pkey_bit_position(pkey);
	/*
         * shift down the relevant bits to the lowest two, then
         * mask off all the other higher bits
         */
	return ((reg >> shift) & PKEY_MASK);
}

static u32 get_pkey(int pkey)
{
	return (u32)get_pkey_bits(__read_pkey_reg(), pkey);
}

static void set_pkey(int pkey, unsigned long pkey_value)
{
	u32 mask = (PKEY_DISABLE_ACCESS | PKEY_DISABLE_WRITE);
	u64 new_pkey_reg;

	assert(!(pkey_value & ~mask));
	new_pkey_reg = set_pkey_bits(__read_pkey_reg(), pkey, pkey_value);
	__write_pkey_reg(new_pkey_reg);
}

void pkey_disable_set(int pkey, int value)
{
	int pkey_new;
	assert(value & (PKEY_DISABLE_ACCESS | PKEY_DISABLE_WRITE));

	pkey_new = get_pkey(pkey);
	pkey_new |= value;
	set_pkey(pkey, pkey_new);
}

void pkey_disable_clear(int pkey, int value)
{
	int pkey_new;
	assert(value & (PKEY_DISABLE_ACCESS | PKEY_DISABLE_WRITE));

	pkey_new = get_pkey(pkey);
	pkey_new &= ~value;

	set_pkey(pkey, pkey_new);
}

void pkey_write_allow(int pkey)
{
	pkey_disable_clear(pkey, PKEY_DISABLE_WRITE);
}
void pkey_write_deny(int pkey)
{
	pkey_disable_set(pkey, PKEY_DISABLE_WRITE);
}
void pkey_access_allow(int pkey)
{
	pkey_disable_clear(pkey, PKEY_DISABLE_ACCESS);
}
void pkey_access_deny(int pkey)
{
	pkey_disable_set(pkey, PKEY_DISABLE_ACCESS);
}

int sys_mprotect(void *ptr, size_t size, unsigned long prot)
{
	int sret;

	printf("%s(0x%p, %zx, prot=%lx)\n", __func__, ptr, size, prot);

	errno = 0;
	sret = syscall(SYS_mprotect_key, ptr, size, prot);
	if (errno) {
		printf("SYS_mprotect sret: %d\n", sret);
		printf("SYS_mprotect prot: 0x%lx\n", prot);
		printf("SYS_mprotect failed, errno: %d\n", errno);
	}
	return sret;
}

int sys_mprotect_pkey(void *ptr, size_t size, unsigned long orig_prot,
		      unsigned long pkey)
{
	int sret;

	printf("%s(0x%p, %zx, prot=%lx, pkey=%lx)\n", __func__, ptr, size,
	       orig_prot, pkey);

	errno = 0;
	sret = syscall(SYS_mprotect_key, ptr, size, orig_prot, pkey);
	if (errno) {
		printf("SYS_mprotect_key sret: %d\n", sret);
		printf("SYS_mprotect_key prot: 0x%lx\n", orig_prot);
		printf("SYS_mprotect_key failed, errno: %d\n", errno);
	}
	return sret;
}

int sys_pkey_alloc(unsigned long flags, unsigned long init_val)
{
	int ret = syscall(SYS_pkey_alloc, flags, init_val);
	printf("%s(flags=%lx, init_val=%lx) syscall ret: %d errno: %d\n",
	       __func__, flags, init_val, ret, errno);
	return ret;
}

int sys_pkey_free(unsigned long pkey)
{
	int ret = syscall(SYS_pkey_free, pkey);
	printf("%s(pkey=%ld) syscall ret: %d\n", __func__, pkey, ret);
	return ret;
}

void signal_handler(int signum, siginfo_t *si, void *vucontext)
{
	printf("%s() signum:%d \n", __func__, signum);
}

void setup_handler(void)
{
	int r, rs;
	struct sigaction newact;
	struct sigaction oldact;

	/* #PF is mapped to sigsegv */
	int signum = SIGSEGV;

	newact.sa_handler = 0;
	newact.sa_sigaction = signal_handler;

	/*sigset_t - signals to block while in the handler */
	/* get the old signal mask. */
	rs = sigprocmask(SIG_SETMASK, 0, &newact.sa_mask);
	assert(rs == 0);

	/* call sa_sigaction, not sa_handler*/
	newact.sa_flags = SA_SIGINFO;

	newact.sa_restorer = 0; /* void(*)(), obsolete */
	r = sigaction(signum, &newact, &oldact);
	assert(r == 0);
}

int pkey_alloc_with_check(bool enforce)
{
	int pkey;
	if (enforce) {
		pkey = sys_pkey_alloc(PKEY_ENFORCE_API, 0);
	} else {
		pkey = sys_pkey_alloc(0, 0);
	}
	assert(pkey > 0);
	return pkey;
}

void *addr1 = (void *)0x5000000;
void *addr2 = (void *)0x5001000;
void *addr3 = (void *)0x5002000;
void *addr4 = (void *)0x5003000;

void setup_single_address_with_pkey(bool enforce, int size, int *pkeyOut,
				    void **ptrOut)
{
	int pkey;
	void *ptr;
	int ret;

	pkey = pkey_alloc_with_check(enforce);

	ptr = mmap(NULL, size, PROT_READ, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
	assert(ptr != (void *)-1);

	// assign pkey to the memory.
	ret = sys_mprotect_pkey((void *)ptr, size, PROT_READ, pkey);
	assert(!ret);

	*pkeyOut = pkey;
	*ptrOut = ptr;
}

void setup_single_fixed_address_with_pkey(bool enforce, int size, int *pkeyOut,
					  void **ptrOut)
{
	int pkey;
	void *ptr;
	int ret;

	pkey = pkey_alloc_with_check(enforce);

	ptr = mmap(addr1, size, PROT_READ, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
	assert(ptr == (void *)addr1);

	// assign pkey to the memory.
	ret = sys_mprotect_pkey((void *)ptr, size, PROT_READ, pkey);
	assert(!ret);

	*pkeyOut = pkey;
	*ptrOut = ptr;
}

void clean_single_address_with_pkey(int pkey, void *ptr, int size)
{
	int ret;
	ret = munmap(ptr, size);
	assert(!ret);

	ret = sys_pkey_free(pkey);
	assert(ret == 0);
}

void setup_two_continues_fixed_address_with_pkey(bool enforce, int size,
						 int *pkeyOut, void **ptrOut,
						 void **ptr2Out)
{
	void *ptr;
	void *ptr2;
	int pkey;
	int ret;

	pkey = pkey_alloc_with_check(enforce);

	ptr = mmap(addr1, size, PROT_READ,
		   MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr == addr1);

	ptr2 = mmap(addr2, size, PROT_READ,
		    MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr2 == addr2);

	// assign pkey to both addresses in the same call (merged)
	ret = sys_mprotect_pkey(ptr, size * 2,
				PROT_READ | PROT_WRITE | PROT_EXEC, pkey);
	assert(!ret);
	*pkeyOut = pkey;
	*ptrOut = ptr;
	*ptr2Out = ptr2;
}

void clean_two_address_with_pkey(int size, int pkey, void *ptr, void *ptr2)
{
	int ret;

	ret = munmap(ptr, size);
	assert(!ret);

	ret = munmap(ptr2, size);
	assert(!ret);

	ret = sys_pkey_free(pkey);
	assert(ret == 0);
}

// pkey_alloc with flags.
void test_pkey_alloc(bool enforce)
{
	int ret;
	printf("%s, enforce=%d\n", __func__, enforce);
	ret = sys_pkey_alloc(0, 0);
	assert(ret > 0);
	ret = sys_pkey_free(ret);
	assert(ret == 0);

	if (enforce) {
		ret = sys_pkey_alloc(PKEY_ENFORCE_API, 0);
		assert(ret > 0);
		ret = sys_pkey_free(ret);
		assert(ret == 0);

		// invalid flag.
		ret = sys_pkey_alloc(0x4, 0);
		assert(ret != 0);
	}
	printf("%s pass\n", __func__);
}

// mmap one address.
// assign pkey on the address.
// mprotect is denied when no-writeable PKRU in enforce mode.
void test_mprotect_single_address(bool enforce)
{
	int pkey;
	int ret;
	void *ptr;
	int size = PAGE_SIZE;

	printf("%s, enforce=%d\n", __func__, enforce);

	setup_single_address_with_pkey(enforce, size, &pkey, &ptr);

	// disable write access.
	pkey_write_deny(pkey);

	ret = sys_mprotect_pkey(ptr, size, PROT_READ | PROT_WRITE, pkey);
	if (enforce) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	ret = sys_mprotect(ptr, size, PROT_READ | PROT_WRITE);
	if (enforce) {
		assert(ret < 0);
	} else {
		assert(ret == 0);
	}

	pkey_write_allow(pkey);

	ret = sys_mprotect_pkey(ptr, size, PROT_READ, pkey);
	assert(!ret);

	ret = sys_mprotect(ptr, size, PROT_READ);
	assert(ret == 0);

	clean_single_address_with_pkey(pkey, ptr, size);
	printf("%s pass\n", __func__);
}

// mmap two address (continuous two pages).
// assign PKEY to them with one mprotect_pkey call (merged address).
// mprotect is denied when non-writeable PKRU in enforce mode.
void test_mprotect_two_address_merge(bool enforce)
{
	int pkey;
	int ret;
	void *ptr;
	void *ptr2;
	int size = PAGE_SIZE;
	printf("%s, enforce=%d\n", __func__, enforce);

	setup_two_continues_fixed_address_with_pkey(enforce, size, &pkey, &ptr,
						    &ptr2);

	// disable write.
	pkey_write_deny(pkey);

	// modify the protection on both addresses (merged).
	ret = sys_mprotect(ptr, size * 2, PROT_READ | PROT_WRITE | PROT_EXEC);
	if (enforce) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	ret = sys_mprotect_pkey(ptr, size * 2,
				PROT_READ | PROT_WRITE | PROT_EXEC, pkey);
	if (enforce) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	pkey_write_allow(pkey);

	// modify the protection on both addresses (merged).
	ret = sys_mprotect(ptr, size * 2, PROT_READ | PROT_WRITE | PROT_EXEC);
	assert(!ret);

	ret = sys_mprotect_pkey(ptr, size * 2,
				PROT_READ | PROT_WRITE | PROT_EXEC, pkey);
	assert(!ret);

	clean_two_address_with_pkey(size, pkey, ptr, ptr2);

	printf("%s pass\n", __func__);
}

void setup_two_continues_fixed_address_protect_second_with_pkey(
	bool enforce, int size, int *pkeyOut, void **ptrOut, void **ptr2Out)
{
	void *ptr;
	void *ptr2;
	int pkey;
	int ret;

	pkey = pkey_alloc_with_check(enforce);

	// mmap two addresses (continious two pages).
	ptr = mmap(addr1, size, PROT_READ,
		   MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr == addr1);

	ptr2 = mmap(addr2, size, PROT_READ,
		    MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr2 == addr2);

	// assign pkey to the second page.
	ret = sys_mprotect_pkey(addr2, size, PROT_READ | PROT_WRITE | PROT_EXEC,
				pkey);
	assert(!ret);

	*pkeyOut = pkey;
	*ptrOut = ptr;
	*ptr2Out = ptr2;
}

// mmap two address (continuous two pages).
// assign PKEY to the second address.
// mprotect on the second address is denied properly.
// mprotect on both addresses (merged) is denied properly.
void test_mprotect_two_address_deny_second(bool enforce)
{
	int pkey;
	int ret;
	void *ptr;
	void *ptr2;
	int size = PAGE_SIZE;
	printf("%s, enforce=%d\n", __func__, enforce);

	setup_two_continues_fixed_address_protect_second_with_pkey(
		enforce, size, &pkey, &ptr, &ptr2);

	// disable write through pkey.
	pkey_write_deny(pkey);

	// modify the first addr is allowed.
	ret = sys_mprotect(ptr, size, PROT_READ | PROT_WRITE | PROT_EXEC);
	assert(!ret);

	// modify the second mmap is protected by pkey.
	ret = sys_mprotect(ptr2, size, PROT_READ | PROT_WRITE | PROT_EXEC);
	if (enforce) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	// mprotect both addresses (merged).
	ret = sys_mprotect_pkey(ptr, size * 2,
				PROT_READ | PROT_WRITE | PROT_EXEC, pkey);
	if (enforce) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	ret = sys_mprotect(ptr, size * 2, PROT_READ | PROT_WRITE | PROT_EXEC);
	if (enforce) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	pkey_write_allow(pkey);

	ret = sys_mprotect_pkey(ptr, size * 2, PROT_READ, pkey);
	assert(!ret);

	ret = sys_mprotect(ptr, size * 2, PROT_READ);
	assert(!ret);

	clean_two_address_with_pkey(size, pkey, ptr, ptr2);
	printf("%s pass\n", __func__);
}

// mmap one address with 4 pages.
// assign PKEY to the second page only.
// mprotect on the first page or second/third pages is allowed.
// mprotect on the second page is protected in enforce mode.
// mprotect on memory range that includes the second pages is protected.
void test_mprotect_vma_middle_addr(bool enforce)
{
	int pkey;
	int ret;
	void *ptr;
	int size = PAGE_SIZE;
	printf("%s, enforce=%d\n", __func__, enforce);

	pkey = pkey_alloc_with_check(enforce);

	// allocate 4 pages.
	ptr = mmap(addr1, size * 4, PROT_READ,
		   MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr == addr1);
	printf("ptr:%p\n", ptr);

	// assign pkey to the second address.
	ret = sys_mprotect_pkey(addr2, size, PROT_READ | PROT_WRITE | PROT_EXEC,
				pkey);
	assert(!ret);

	// disable write through pkey.
	pkey_write_deny(pkey);

	// modify to the first page is allowed.
	ret = sys_mprotect(addr1, size, PROT_READ | PROT_WRITE | PROT_EXEC);
	assert(!ret);

	// modify to the second page is protected by pkey.
	ret = sys_mprotect(addr2, size, PROT_READ | PROT_WRITE | PROT_EXEC);
	if (enforce) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	// modify to the third/fouth page is allowed.
	ret = sys_mprotect(addr3, size * 2, PROT_READ | PROT_WRITE | PROT_EXEC);
	assert(!ret);

	// modify to memory range that includes the second page is protected.
	ret = sys_mprotect_pkey(addr1, size * 4,
				PROT_READ | PROT_WRITE | PROT_EXEC, pkey);
	if (enforce) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	ret = sys_mprotect(ptr, size * 4, PROT_READ | PROT_WRITE | PROT_EXEC);
	if (enforce) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}
	pkey_write_allow(pkey);

	ret = sys_mprotect(addr2, size, PROT_READ | PROT_WRITE | PROT_EXEC);
	assert(!ret);

	ret = sys_mprotect_pkey(addr1, size * 4,
				PROT_READ | PROT_WRITE | PROT_EXEC, pkey);
	assert(!ret);

	// munmap and mmap is 1:1 mapping, we can't merge address during munmap.
	ret = munmap(ptr, size * 4);
	assert(!ret);

	ret = sys_pkey_free(pkey);
	assert(ret == 0);
	printf("%s pass\n", __func__);
}

// mmap one address with one page.
// assign PKEY to the address.
// mprotect on the address but with size of 4 pages(should fail).
void test_mprotect_overflow_addr(bool enforce)
{
	int pkey;
	int ret;
	void *ptr;
	int size = PAGE_SIZE;
	printf("%s, enforce=%d\n", __func__, enforce);

	setup_single_fixed_address_with_pkey(enforce, size, &pkey, &ptr);

	// disable write through pkey.
	pkey_write_deny(pkey);

	// mprotect 4 pages, will fail.
	ret = sys_mprotect(ptr, size * 4, PROT_READ | PROT_WRITE | PROT_EXEC);
	assert(ret < 0);

	ret = sys_mprotect_pkey(ptr, size * 4,
				PROT_READ | PROT_WRITE | PROT_EXEC, pkey);
	assert(ret < 0);

	pkey_write_allow(pkey);

	ret = sys_mprotect(ptr, size * 4, PROT_READ | PROT_WRITE | PROT_EXEC);
	assert(ret < 0);

	ret = sys_mprotect_pkey(ptr, size * 4,
				PROT_READ | PROT_WRITE | PROT_EXEC, pkey);
	assert(ret < 0);

	clean_single_address_with_pkey(pkey, ptr, size);
	printf("%s pass\n", __func__);
}

// mmap one address with one page.
// assign PKEY to the address.
// munmap on the address is protected.
void test_munmap_single_address(bool enforce)
{
	int pkey;
	int ret;
	void *ptr;
	int size = PAGE_SIZE;

	printf("%s, enforce=%d\n", __func__, enforce);

	setup_single_address_with_pkey(enforce, size, &pkey, &ptr);

	// disable write access.
	pkey_write_deny(pkey);

	ret = munmap(ptr, size);
	if (enforce) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	pkey_write_allow(pkey);

	if (enforce) {
		ret = munmap(ptr, size);
		assert(!ret);
	}

	clean_single_address_with_pkey(pkey, ptr, size);

	printf("%s pass\n", __func__);
}

// mmap two address (continuous two pages).
// assign PKEY to them with one mprotect_pkey call (merged address).
// munmap two address in one call (merged address).
void test_munmap_two_address_merge(bool enforce)
{
	int pkey;
	int ret;
	void *ptr;
	void *ptr2;
	int size = PAGE_SIZE;
	printf("%s, enforce=%d\n", __func__, enforce);

	if (enforce) {
		pkey = sys_pkey_alloc(PKEY_ENFORCE_API, 0);
	} else {
		pkey = sys_pkey_alloc(0, 0);
	}
	assert(pkey > 0);

	ptr = mmap(addr1, size, PROT_READ,
		   MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr == addr1);

	ptr2 = mmap(addr2, size, PROT_READ,
		    MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr2 != (void *)-1);
	assert(ptr2 == addr2);

	// assign PKEY to them with one mprotect_pkey call (merged).
	ret = sys_mprotect_pkey(ptr, size * 2,
				PROT_READ | PROT_WRITE | PROT_EXEC, pkey);
	assert(!ret);

	// disable write.
	pkey_write_deny(pkey);

	// munmap on both addresses with one call (merged).
	ret = munmap(ptr, size * 2);
	if (enforce) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	pkey_write_allow(pkey);

	if (enforce) {
		ret = munmap(ptr, size * 2);
		assert(!ret);
	}

	ret = sys_pkey_free(pkey);
	assert(ret == 0);
	printf("%s pass\n", __func__);
}

// mmap two address (continuous two pages).
// assign PKEY to the second address.
// munmap on the second address is protected.
void test_munmap_two_address_deny_second(bool enforce)
{
	int pkey;
	int ret;
	void *ptr;
	void *ptr2;
	int size = PAGE_SIZE;
	printf("%s, enforce=%d\n", __func__, enforce);

	if (enforce) {
		pkey = sys_pkey_alloc(PKEY_ENFORCE_API, 0);
	} else {
		pkey = sys_pkey_alloc(0, 0);
	}
	assert(pkey > 0);

	ptr = mmap(addr1, size, PROT_READ,
		   MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr == addr1);

	ptr2 = mmap(addr2, size, PROT_READ,
		    MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr2 != (void *)-1);
	assert(ptr2 == addr2);

	// assign pkey to the second page.
	ret = sys_mprotect_pkey(addr2, size, PROT_READ | PROT_WRITE | PROT_EXEC,
				pkey);
	assert(!ret);

	// disable write through pkey.
	pkey_write_deny(pkey);

	ret = munmap(ptr, size * 2);
	if (enforce) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	pkey_write_allow(pkey);

	if (enforce) {
		ret = munmap(ptr, size);
		assert(!ret);

		ret = munmap(ptr2, size);
		assert(!ret);
	}

	ret = sys_pkey_free(pkey);
	assert(ret == 0);
	printf("%s pass\n", __func__);
}

// mmap two address (continuous two pages).
// assign PKEY to the second address.
// munmap on the range that includes the second address.
void test_munmap_two_address_deny_range(bool enforce)
{
	int pkey;
	int ret;
	void *ptr;
	void *ptr2;
	int size = PAGE_SIZE;
	printf("%s, enforce=%d\n", __func__, enforce);

	if (enforce) {
		pkey = sys_pkey_alloc(PKEY_ENFORCE_API, 0);
	} else {
		pkey = sys_pkey_alloc(0, 0);
	}
	assert(pkey > 0);

	ptr = mmap(addr1, size, PROT_READ,
		   MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr == addr1);

	ptr2 = mmap(addr2, size, PROT_READ,
		    MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr2 == addr2);

	// assign pkey to the second page.
	ret = sys_mprotect_pkey(addr2, size, PROT_READ | PROT_WRITE | PROT_EXEC,
				pkey);
	assert(!ret);

	// disable write through pkey.
	pkey_write_deny(pkey);

	ret = munmap(ptr, size * 2);
	if (enforce) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	pkey_write_allow(pkey);

	if (enforce) {
		ret = munmap(ptr, size * 2);
		assert(!ret);
	}

	ret = sys_pkey_free(pkey);
	assert(ret == 0);
	printf("%s pass\n", __func__);
}

// mmap one address with 4 pages.
// assign PKEY to the second page only.
// mprotect on the first page or second/third pages is allowed.
// mprotect on the second page is protected in enforce mode.
// mprotect on memory range that includes the second pages is protected.
void test_munmap_vma_middle_addr(bool enforce)
{
	int pkey;
	int ret;
	void *ptr;
	int size = PAGE_SIZE;
	printf("%s, enforce=%d\n", __func__, enforce);

	if (enforce) {
		pkey = sys_pkey_alloc(PKEY_ENFORCE_API, 0);
	} else {
		pkey = sys_pkey_alloc(0, 0);
	}
	assert(pkey > 0);

	// allocate 4 pages.
	ptr = mmap(addr1, size * 4, PROT_READ,
		   MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr == addr1);
	printf("ptr:%p\n", ptr);

	// assign pkey to the second address.
	ret = sys_mprotect_pkey(addr2, size, PROT_READ | PROT_WRITE | PROT_EXEC,
				pkey);
	assert(!ret);

	// disable write through pkey.
	pkey_write_deny(pkey);

	// munmap support merge, we are going to make sure we don't regress.
	ret = munmap(addr1, size * 4);
	if (enforce) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	pkey_write_allow(pkey);

	if (enforce) {
		ret = munmap(ptr, size * 4);
		assert(!ret);
	}

	ret = sys_pkey_free(pkey);
	assert(ret == 0);
	printf("%s pass\n", __func__);
}

// mmap one address with one page.
// assign PKEY to the address.
// munmap on the address but with size of 4 pages(should OK).
void test_munmap_overflow_addr(bool enforce)
{
	int pkey;
	int ret;
	void *ptr;
	int size = PAGE_SIZE;
	printf("%s, enforce=%d\n", __func__, enforce);

	setup_single_fixed_address_with_pkey(enforce, size, &pkey, &ptr);

	// disable write through pkey.
	pkey_write_deny(pkey);

	// Interesting enough, this is allowed, even the other 3 pages are not allocated.
	ret = munmap(addr1, size * 4);
	if (enforce) {
		assert(ret < 0);
	} else {
		assert(!ret);
	}

	pkey_write_allow(pkey);

	if (enforce) {
		ret = munmap(addr1, size * 4);
		assert(!ret);
	}

	clean_single_address_with_pkey(pkey, ptr, size);
}

// use write-deny pkey and see if program can exit properly.
// This is manual test, run it at end if needed.
void test_exit_munmap_disable_write()
{
	int pkey;
	int ret;
	void *ptr;
	int size = PAGE_SIZE;
	printf("%s, enforce=%d\n", __func__, true);

	pkey = sys_pkey_alloc(PKEY_ENFORCE_API, 0);
	assert(pkey > 0);

	// allocate 1 page.
	ptr = mmap(addr1, size, PROT_READ,
		   MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr == addr1);
	printf("ptr:%p\n", ptr);

	// assign pkey to the first address.
	ret = sys_mprotect_pkey(addr1, size, PROT_READ | PROT_WRITE | PROT_EXEC,
				pkey);
	assert(!ret);

	// disable write through pkey.
	pkey_write_deny(pkey);

	ret = munmap(addr1, size);
	assert(ret < 0);
}

// use disable-all pkey and see if program can exit properly.
// This is manual test, run it at end if needed.
void test_exit_munmap_disable_all()
{
	int pkey;
	int ret;
	void *ptr;
	int size = PAGE_SIZE;
	printf("%s, enforce=%d\n", __func__, true);

	pkey = sys_pkey_alloc(PKEY_ENFORCE_API, 0);
	assert(pkey > 0);

	// allocate 1 page.
	ptr = mmap(addr1, size, PROT_READ,
		   MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0);
	assert(ptr == addr1);
	printf("ptr:%p\n", ptr);

	// assign pkey to the first address.
	ret = sys_mprotect_pkey(addr1, size, PROT_READ | PROT_WRITE | PROT_EXEC,
				pkey);
	assert(!ret);

	// disable write through pkey.
	pkey_access_deny(pkey);

	ret = munmap(addr1, size);
	assert(ret < 0);
}

void test_enforce_api()
{
	for (int i = 0; i < 2; i++) {
		bool enforce = (i == 1);
		test_pkey_alloc(enforce);

		//test_mprotect_single_address(enforce);
		//test_mprotect_two_address_merge(enforce);
		test_mprotect_two_address_deny_second(enforce);
		test_mprotect_vma_middle_addr(enforce);
		test_mprotect_overflow_addr(enforce);

		test_munmap_single_address(enforce);
		test_munmap_two_address_merge(enforce);
		test_munmap_two_address_deny_second(enforce);
		test_munmap_two_address_deny_range(enforce);
		test_munmap_vma_middle_addr(enforce);
		test_munmap_overflow_addr(enforce);
	}

	//test_exit_munmap_disable_write();
	//test_exit_munmap_disable_all();
}

int main(void)
{
	int pkeys_supported = is_pkeys_supported();
	printf("has pkeys: %d\n", pkeys_supported);
	if (!pkeys_supported) {
		printf("PKEY not supported, skip the test.\n");
		exit(0);
	}

	//setup_handler();
	test_enforce_api();
	printf("done (all tests OK)\n");
	return 0;
}
