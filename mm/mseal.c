// SPDX-License-Identifier: GPL-2.0
/*
 *  Implement mseal() syscall.
 *
 *  Copyright (c) 2023 Google, Inc.
 *
 *  Author: Jeff Xu <jeffxu@chromium.org>
 */

#include <linux/mman.h>
#include <linux/mm.h>
#include <linux/syscalls.h>
#include <linux/sched.h>
#include "internal.h"

static bool can_do_mseal(unsigned long types, unsigned long flags)
{
	/* check types is a valid bitmap */
	if (types & ~MM_SEAL_ALL)
		return false;

	/* flags isn't used for now */
	if (flags)
		return false;

	return true;
}

/*
 * Check if a seal type can be added to VMA.
 */
static bool can_add_vma_seals(struct vm_area_struct *vma, unsigned long newSeals)
{
	/* When SEAL_MSEAL is set, reject if a new type of seal is added */
	if ((vma->vm_seals & MM_SEAL_SEAL) &&
	    (newSeals & ~(vma_seals(vma))))
		return false;

	return true;
}

static int mseal_fixup(struct vma_iterator *vmi, struct vm_area_struct *vma,
		struct vm_area_struct **prev, unsigned long start,
		unsigned long end, unsigned long addtypes)
{
	int ret = 0;

	if (addtypes & ~(vma_seals(vma))) {
		/*
		 * Handle split at start and end.
		 * For now sealed VMA doesn't merge with other VMAs.
		 * This will be updated in later commit to make
		 * sealed VMA also mergeable.
		 */
		if (start != vma->vm_start) {
			ret = split_vma(vmi, vma, start, 1);
			if (ret)
				goto out;
		}

		if (end != vma->vm_end) {
			ret = split_vma(vmi, vma, end, 0);
			if (ret)
				goto out;
		}

		vma->vm_seals |= addtypes;
	}

out:
	*prev = vma;
	return ret;
}

/*
 * Check for do_mseal:
 * 1> start is part of a valid vma.
 * 2> end is part of a valid vma.
 * 3> No gap (unallocated address) between start and end.
 * 4> requested seal type can be added in given address range.
 */
static int check_mm_seal(unsigned long start, unsigned long end,
			 unsigned long newtypes)
{
	struct vm_area_struct *vma;
	unsigned long nstart = start;

	VMA_ITERATOR(vmi, current->mm, start);

	/* going through each vma to check */
	for_each_vma_range(vmi, vma, end) {
		if (vma->vm_start > nstart)
			/* unallocated memory found */
			return -ENOMEM;

		if (!can_add_vma_seals(vma, newtypes))
			return -EACCES;

		if (vma->vm_end >= end)
			return 0;

		nstart = vma->vm_end;
	}

	return -ENOMEM;
}

/*
 * Apply sealing.
 */
static int apply_mm_seal(unsigned long start, unsigned long end,
			 unsigned long newtypes)
{
	unsigned long nstart, nend;
	struct vm_area_struct *vma, *prev = NULL;
	struct vma_iterator vmi;
	int error = 0;

	vma_iter_init(&vmi, current->mm, start);
	vma = vma_find(&vmi, end);

	prev = vma_prev(&vmi);
	if (start > vma->vm_start)
		prev = vma;

	nstart = start;

	/* going through each vma to update */
	for_each_vma_range(vmi, vma, end) {
		nend = vma->vm_end;
		if (nend > end)
			nend = end;

		error = mseal_fixup(&vmi, vma, &prev, nstart, nend, newtypes);
		if (error)
			break;

		nstart = vma->vm_end;
	}

	return error;
}

/*
 * mseal(2) seals the VM's meta data from
 * selected syscalls.
 *
 * addr/len: VM address range.
 *
 *  The address range by addr/len must meet:
 *   start (addr) must be in a valid VMA.
 *   end (addr + len) must be in a valid VMA.
 *   no gap (unallocated memory) between start and end.
 *   start (addr) must be page aligned.
 *
 *  len: len will be page aligned implicitly.
 *
 *  types: bit mask for sealed syscalls.
 *   MM_SEAL_BASE: prevent VMA from:
 *   1> Unmapping, moving to another location, and shrinking.
 *      Those can leave an empty space, then be replaced with
 *      a VMA with a new set of attributes.
 *   2> Move or expand another vma into current location.
 *   3> Modifying sealed VMA via mmap(MAP_FIXED).
 *   4> Size expansion doesn't seem to have any specific risks
 *      for the sealed VMAs. However, we're not sure if there's
 *      a use case for a sealed VMA to be expandable.
 *
 *   MM_SEAL_PROT_PKEY: prevent mprotect(2)/pkey_mprotect(2).
 *     Setting this imples MM_SEAL_BASE is also set.
 *
 *  flags: reserved.
 *
 * return values:
 *  zero: success
 *  -EINVAL:
 *   invalid seal type.
 *   invalid input flags.
 *   addr is not page aligned.
 *   addr + len overflow.
 *  -ENOMEM:
 *   addr is not a valid address (not allocated).
 *   end (addr + len) is not a valid address.
 *   a gap (unallocated memory) between start and end.
 *  -EACCES:
 *   MM_SEAL_SEAL is set, adding a new seal is rejected.
 *
 * Note:
 *  user can call mseal(2) multiple times to add new seal types.
 *  adding an already added seal type is a no-action (no error).
 *  adding a new seal type after MM_SEAL_SEAL will be rejected.
 *  unseal() or removing a seal type is not supported.
 */
static int do_mseal(unsigned long start, size_t len_in, unsigned long types,
		    unsigned long flags)
{
	int ret = 0;
	unsigned long end;
	struct mm_struct *mm = current->mm;
	size_t len;

	/* MM_SEAL_BASE is set when other seal types are set */
	if (types & MM_SEAL_PROT_PKEY)
		types |= MM_SEAL_BASE;

	if (!can_do_mseal(types, flags))
		return -EINVAL;

	start = untagged_addr(start);
	if (!PAGE_ALIGNED(start))
		return -EINVAL;

	len = PAGE_ALIGN(len_in);
	/* Check to see whether len was rounded up from small -ve to zero */
	if (len_in && !len)
		return -EINVAL;

	end = start + len;
	if (end < start)
		return -EINVAL;

	if (end == start)
		return 0;

	if (mmap_write_lock_killable(mm))
		return -EINTR;

	ret = check_mm_seal(start, end, types);
	if (ret)
		goto out;

	ret = apply_mm_seal(start, end, types);

out:
	mmap_write_unlock(current->mm);
	return ret;
}

SYSCALL_DEFINE4(mseal, unsigned long, start, size_t, len, unsigned long, types, unsigned long,
		flags)
{
	return do_mseal(start, len, types, flags);
}
