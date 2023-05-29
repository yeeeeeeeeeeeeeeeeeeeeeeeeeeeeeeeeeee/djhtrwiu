/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _ASM_X86_PKEYS_H
#define _ASM_X86_PKEYS_H

/*
 * If more than 16 keys are ever supported, a thorough audit
 * will be necessary to ensure that the types that store key
 * numbers and masks have sufficient capacity.
 */
#define arch_max_pkey() (cpu_feature_enabled(X86_FEATURE_OSPKE) ? 16 : 1)

extern int arch_set_user_pkey_access(struct task_struct *tsk, int pkey,
		unsigned long init_val);

static inline bool arch_pkeys_enabled(void)
{
	return cpu_feature_enabled(X86_FEATURE_OSPKE);
}

/*
 * Try to dedicate one of the protection keys to be used as an
 * execute-only protection key.
 */
extern int __execute_only_pkey(struct mm_struct *mm);
static inline int execute_only_pkey(struct mm_struct *mm)
{
	if (!cpu_feature_enabled(X86_FEATURE_OSPKE))
		return ARCH_DEFAULT_PKEY;

	return __execute_only_pkey(mm);
}

extern int __arch_override_mprotect_pkey(struct vm_area_struct *vma,
		int prot, int pkey);
static inline int arch_override_mprotect_pkey(struct vm_area_struct *vma,
		int prot, int pkey)
{
	if (!cpu_feature_enabled(X86_FEATURE_OSPKE))
		return 0;

	return __arch_override_mprotect_pkey(vma, prot, pkey);
}

extern int __arch_set_user_pkey_access(struct task_struct *tsk, int pkey,
		unsigned long init_val);

#define ARCH_VM_PKEY_FLAGS (VM_PKEY_BIT0 | VM_PKEY_BIT1 | VM_PKEY_BIT2 | VM_PKEY_BIT3)

#define mm_pkey_allocation_map(mm)	(mm->context.pkey_allocation_map)
#define mm_set_pkey_allocated(mm, pkey) do {		\
	mm_pkey_allocation_map(mm) |= (1U << pkey);	\
} while (0)
#define mm_set_pkey_free(mm, pkey) do {			\
	mm_pkey_allocation_map(mm) &= ~(1U << pkey);	\
} while (0)

#define mm_pkey_enforce_api_map(mm) (mm->context.pkey_enforce_api_map)
#define mm_set_pkey_enforce_api(mm, pkey)                                      \
	{                                                                      \
		mm_pkey_enforce_api_map(mm) |= (1U << pkey);                   \
	}

#define mm_clear_pkey_enforce_api(mm, pkey)                                    \
	{                                                                      \
		mm_pkey_enforce_api_map(mm) &= ~(1U << pkey);                  \
	}

static inline
bool mm_pkey_is_allocated(struct mm_struct *mm, int pkey)
{
	/*
	 * "Allocated" pkeys are those that have been returned
	 * from pkey_alloc() or pkey 0 which is allocated
	 * implicitly when the mm is created.
	 */
	if (pkey < 0)
		return false;
	if (pkey >= arch_max_pkey())
		return false;
	/*
	 * The exec-only pkey is set in the allocation map, but
	 * is not available to any of the user interfaces like
	 * mprotect_pkey().
	 */
	if (pkey == mm->context.execute_only_pkey)
		return false;

	return mm_pkey_allocation_map(mm) & (1U << pkey);
}

/*
 * Return true if the pkey has ENFORCE_API flag during allocation.
 */
static inline bool mm_pkey_enforce_api(struct mm_struct *mm, int pkey)
{
	/*
	 * Only pkey created by user space has the flag.
	 * execute_only_pkey check is in mm_pkey_is_allocated().
	 */
	if (pkey != ARCH_DEFAULT_PKEY && mm_pkey_is_allocated(mm, pkey))
		return mm_pkey_enforce_api_map(mm) & (1U << pkey);

	return false;
}

/*
 * Returns a positive, 4-bit key on success, or -1 on failure.
 */
static inline int mm_pkey_alloc(struct mm_struct *mm, unsigned long flags)
{
	/*
	 * Note: this is the one and only place we make sure
	 * that the pkey is valid as far as the hardware is
	 * concerned.  The rest of the kernel trusts that
	 * only good, valid pkeys come out of here.
	 */
	u16 all_pkeys_mask = ((1U << arch_max_pkey()) - 1);
	int ret;

	/*
	 * Are we out of pkeys?  We must handle this specially
	 * because ffz() behavior is undefined if there are no
	 * zeros.
	 */
	if (mm_pkey_allocation_map(mm) == all_pkeys_mask)
		return -1;

	ret = ffz(mm_pkey_allocation_map(mm));

	mm_set_pkey_allocated(mm, ret);

	if (flags & PKEY_ENFORCE_API)
		mm_set_pkey_enforce_api(mm, ret);

	return ret;
}

static inline
int mm_pkey_free(struct mm_struct *mm, int pkey, enum caller_origin called)
{
	if (!mm_pkey_is_allocated(mm, pkey))
		return -EINVAL;

	/*
	 * When called by syscall from userspace, check if the calling
	 * thread has the PKEY permission to modify the memory mapping.
	 */
	if (called == ON_BEHALF_OF_USERSPACE && !__pkru_allows_write(read_pkru(), pkey))
		return -EACCES;

	mm_clear_pkey_enforce_api(mm, pkey);
	mm_set_pkey_free(mm, pkey);

	return 0;
}

extern int arch_set_user_pkey_access(struct task_struct *tsk, int pkey,
		unsigned long init_val);
extern int __arch_set_user_pkey_access(struct task_struct *tsk, int pkey,
		unsigned long init_val);

static inline int vma_pkey(struct vm_area_struct *vma)
{
	unsigned long vma_pkey_mask = VM_PKEY_BIT0 | VM_PKEY_BIT1 |
				      VM_PKEY_BIT2 | VM_PKEY_BIT3;

	return (vma->vm_flags & vma_pkey_mask) >> VM_PKEY_SHIFT;
}

static inline bool arch_check_pkey_alloc_flags(unsigned long flags)
{
	unsigned long valid_flags = PKEY_ENFORCE_API;

	if (flags & ~valid_flags)
		return false;

	return true;
}

static inline int __arch_check_vma_pkey_for_write(struct vm_area_struct *vma)
{
	int pkey = vma_pkey(vma);

	if (mm_pkey_enforce_api(vma->vm_mm, pkey)) {
		if (!__pkru_allows_write(read_pkru(), pkey))
			return -EACCES;
	}

	return 0;
}

/*
 * arch_check_pkey_enforce_api is used by the kernel to enforce
 * PKEY_ENFORCE_API flag.
 * It checks whether the calling thread  has write access to the PKRU
 * for a given range of memory. If the  memory range is protected by
 * PKEY_ENFORCE_API, then the thread must  have write access to the
 * PKRU in order to make changes to the memory  mapping, such as
 * mprotect/munmap.
 */
static inline int arch_check_pkey_enforce_api(struct mm_struct *mm,
					      unsigned long start,
					      unsigned long end)
{
	int error;
	struct vm_area_struct *vma;

	if (!arch_pkeys_enabled())
		return 0;

	while (true) {
		vma = find_vma_intersection(mm, start, end);
		if (!vma)
			break;

		error = __arch_check_vma_pkey_for_write(vma);
		if (error)
			return error;

		if (vma->vm_end >= end)
			break;

		start = vma->vm_end;
	}

	return 0;
}

#endif /*_ASM_X86_PKEYS_H */
