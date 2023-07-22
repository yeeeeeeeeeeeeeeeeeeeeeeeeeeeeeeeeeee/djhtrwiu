// SPDX-License-Identifier: GPL-2.0
/*
 *  Implement mseal() syscall.
 *
 *  Copyright 2023 Google Inc.
 *
 *  Author: Jeff Xu <jeffxu@google.com>
 */

#include <linux/mman.h>
#include <linux/mm.h>
#include <linux/syscalls.h>
#include <linux/sched.h>
#include "internal.h"

#define MM_SEAL_ALL ( \
	MM_SEAL_MSEAL | \
	MM_SEAL_MPROTECT | \
	MM_SEAL_MUNMAP | \
	MM_SEAL_MMAP | \
	MM_SEAL_MREMAP)

static bool can_do_mseal(unsigned int types, unsigned int flags)
{
	if (types & ~MM_SEAL_ALL)
		return false;

	if (flags)
		return false;

	return true;
}

/*
 * Check if the vma is allowed to be modified.
 */
bool can_modify_vma(struct vm_area_struct *vma, enum mm_action action,
		    enum caller_origin called)
{
	if (called == ON_BEHALF_OF_KERNEL)
		return true;

	switch (action) {
	case MM_ACTION_MPROTECT:
		if (vma->vm_seals & VM_SEAL_MPROTECT)
			return false;
		break;

	case MM_ACTION_MUNMAP:
		if (vma->vm_seals & VM_SEAL_MUNMAP)
			return false;
		break;

	case MM_ACTION_MREMAP:
		if (vma->vm_seals & VM_SEAL_MREMAP)
			return false;
		break;

	case MM_ACTION_MMAP:
		if (vma->vm_seals & VM_SEAL_MMAP)
			return false;
		break;
	}

	return true;
}

/*
 * Check if the vmas of memory range are allowed to be modified.
 */
bool can_modify_mm(struct mm_struct *mm, unsigned long start, unsigned long end,
		   enum mm_action action, enum caller_origin called)

{
	struct vm_area_struct *vma;

	while (true) {
		vma = find_vma_intersection(mm, start, end);
		if (!vma)
			break;

		if (!can_modify_vma(vma, action, called))
			return false;

		if (end < vma->vm_end)
			break;

		start = vma->vm_end;
	}

	// Allow by default.
	return true;
}

/*
 * Check if a seal type can be added to VMA.
 */
static bool can_add_vma_seals(struct vm_area_struct *vma, unsigned int newSeals)
{
	if ((vma->vm_seals & VM_SEAL_MSEAL) && (newSeals & ~vma->vm_seals))
		return false;

	return true;
}

static int mseal_fixup(struct vm_area_struct *vma, struct vm_area_struct **prev,
		       unsigned long start, unsigned long end,
		       unsigned int addflags)
{
	struct mm_struct *mm = vma->vm_mm;
	int ret = 0;

	if (addflags & ~vma->vm_seals) {
		/*
		 * Handle split at start and end.
		 * Note: sealed VMA doesn't merge with other VMAs.
		 */
		if (start != vma->vm_start) {
			ret = split_vma(mm, vma, start, 1);
			if (ret)
				goto out;
		}

		if (end != vma->vm_end) {
			ret = split_vma(mm, vma, end, 0);
			if (ret)
				goto out;
		}

		vma->vm_seals |= addflags;
	}

out:
	*prev = vma;
	return ret;
}

static unsigned int convert_user_seal_type(unsigned int types)
{
	unsigned int newtypes = VM_SEAL_NONE;

	if (types & MM_SEAL_MSEAL)
		newtypes |= VM_SEAL_MSEAL;

	if (types & MM_SEAL_MPROTECT)
		newtypes |= VM_SEAL_MPROTECT;

	if (types & MM_SEAL_MUNMAP)
		newtypes |= VM_SEAL_MUNMAP;

	if (types & MM_SEAL_MMAP)
		newtypes |= VM_SEAL_MMAP;

	if (types & MM_SEAL_MREMAP)
		newtypes |= VM_SEAL_MREMAP;

	return newtypes;
}

static int apply_mm_seal(unsigned long start, unsigned long end,
			 unsigned int types)
{
	unsigned long nstart, tmp;
	struct vm_area_struct *vma, *prev = NULL;
	int error;
	unsigned int newtypes = convert_user_seal_type(types);

	vma = find_vma(current->mm, start);
	if (!vma || vma->vm_start > start)
		return -ENOMEM;

	prev = vma->vm_prev;
	if (start > vma->vm_start)
		prev = vma;
	for (nstart = start;;) {
		/* Here we know that vma->vm_start <= nstart < vma->vm_end. */
		tmp = vma->vm_end;
		if (tmp > end)
			tmp = end;

		if (!can_add_vma_seals(vma, newtypes))
			return -EACCES;

		error = mseal_fixup(vma, &prev, nstart, tmp, newtypes);
		if (error)
			break;

		nstart = tmp;
		if (nstart < prev->vm_end)
			nstart = prev->vm_end;
		if (nstart >= end)
			break;

		vma = prev->vm_next;
		if (!vma || vma->vm_start != nstart) {
			error = -ENOMEM;
			break;
		}
	}

	return error;
}

static int do_mseal(unsigned long start, size_t len, unsigned int types,
		    unsigned int flags)
{
	int ret = 0;
	unsigned long end;
	struct mm_struct *mm = current->mm;

	if (!can_do_mseal(types, flags))
		return -EINVAL;

	start = untagged_addr(start);
	if (start & ~PAGE_MASK)
		return -EINVAL;

	if (!len)
		return 0;

	len = PAGE_ALIGN(len);
	end = start + len;
	if (end <= start)
		return -ENOMEM;

	if (mmap_write_lock_killable(mm))
		return -EINTR;

	ret = apply_mm_seal(start, end, types);

	mmap_write_unlock(current->mm);
	return ret;
}

SYSCALL_DEFINE4(mseal, unsigned long, start, size_t, len, unsigned int, types, unsigned int,
		flags)
{
	return do_mseal(start, len, types, flags);
}
