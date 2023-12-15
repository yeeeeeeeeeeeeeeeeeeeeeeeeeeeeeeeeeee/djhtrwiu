// SPDX-License-Identifier: GPL-2.0
/*
 *  Implement mseal() syscall.
 *
 *  Copyright (c) 2023 Google, Inc.
 *
 *  Author: Jeff Xu <jeffxu@chromium.org>
 */

#include <linux/mempolicy.h>
#include <linux/mman.h>
#include <linux/mm.h>
#include <linux/mm_inline.h>
#include <linux/mmu_context.h>
#include <linux/syscalls.h>
#include <linux/sched.h>
#include "internal.h"

static bool can_do_mseal(unsigned long types, unsigned long flags)
{
	/* check types is a valid bitmap. */
	if (types & ~MM_SEAL_ALL)
		return false;

	/* flags isn't used for now. */
	if (flags)
		return false;

	return true;
}

/*
 * check if a vma is sealed for modification.
 * return true, if modification is allowed.
 */
bool can_modify_vma(struct vm_area_struct *vma,
		    unsigned long checkSeals)
{
	if (checkSeals & vma_seals(vma))
		return false;

	return true;
}

/*
 * Check if the vmas of a memory range are allowed to be modified.
 * the memory ranger can have a gap (unallocated memory).
 * return true, if it is allowed.
 */
bool can_modify_mm(struct mm_struct *mm, unsigned long start, unsigned long end,
		   unsigned long checkSeals)
{
	struct vm_area_struct *vma;

	VMA_ITERATOR(vmi, mm, start);

	if (!checkSeals)
		return true;

	/* going through each vma to check. */
	for_each_vma_range(vmi, vma, end) {
		if (!can_modify_vma(vma, checkSeals))
			return false;
	}

	/* Allow by default. */
	return true;
}

static bool is_madv_discard(int behavior)
{
	return	behavior &
		(MADV_FREE | MADV_DONTNEED | MADV_DONTNEED_LOCKED |
		 MADV_REMOVE | MADV_DONTFORK | MADV_WIPEONFORK);
}

static bool is_ro_anon(struct vm_area_struct *vma)
{
	/* check anonymous mapping. */
	if (vma->vm_file || vma->vm_flags & VM_SHARED)
		return false;

	/*
	 * check for non-writable:
	 * PROT=RO or PKRU is not writeable.
	 */
	if (!(vma->vm_flags & VM_WRITE) ||
		!arch_vma_access_permitted(vma, true, false, false))
		return true;

	return false;
}

/*
 * Check if the vmas of a memory range are allowed to be modified by madvise.
 * the memory ranger can have a gap (unallocated memory).
 * return true, if it is allowed.
 */
bool can_modify_mm_madv(struct mm_struct *mm, unsigned long start, unsigned long end,
		int behavior)
{
	struct vm_area_struct *vma;

	VMA_ITERATOR(vmi, mm, start);

	if (!is_madv_discard(behavior))
		return true;

	/* going through each vma to check. */
	for_each_vma_range(vmi, vma, end)
		if (is_ro_anon(vma) && !can_modify_vma(
			vma, MM_SEAL_DISCARD_RO_ANON))
			return false;

	/* Allow by default. */
	return true;
}

/*
 * Check if a seal type can be added to VMA.
 */
static bool can_add_vma_seals(struct vm_area_struct *vma, unsigned long newSeals)
{
	/* if map is not sealable, reject. */
	if (!is_vma_sealable(vma))
		return false;

	/* When SEAL_MSEAL is set, reject if a new type of seal is added. */
	if ((vma->vm_seals & MM_SEAL_SEAL) &&
	    (newSeals & ~(vma_enabled_seals(vma))))
		return false;

	/*
	 * For simplicity, we allow adding all sealing types during mmap or mseal.
	 * The actual sealing check will happen later during particular action.
	 * E.g. For MM_SEAL_DISCARD_RO_ANON, we always allow adding it, at the
	 * time madvice() call, we will check if the sealing condition isn't met.
	 */
	return true;
}

static int mseal_fixup(struct vma_iterator *vmi, struct vm_area_struct *vma,
		struct vm_area_struct **prev, unsigned long start,
		unsigned long end, unsigned long addtypes)
{
	pgoff_t pgoff;
	int ret = 0;
	unsigned long newtypes =  vma_seals(vma) | addtypes;

	if (newtypes != vma_seals(vma)) {
		/*
		 * Attempt to merge with prev and next vma.
		 */
		pgoff = vma->vm_pgoff + ((start - vma->vm_start) >> PAGE_SHIFT);
		*prev = vma_merge(vmi, vma->vm_mm, *prev, start, end, vma->vm_flags,
				vma->anon_vma, vma->vm_file, pgoff, vma_policy(vma),
				vma->vm_userfaultfd_ctx, anon_vma_name(vma), newtypes);
		if (*prev) {
			vma = *prev;
			goto out;
		}

		/*
		 * Handle split at start and end.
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

		vma->vm_seals = newtypes;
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
 * 5> map is sealable.
 */
static int check_mm_seal(unsigned long start, unsigned long end,
			 unsigned long newtypes)
{
	struct vm_area_struct *vma;
	unsigned long nstart = start;

	VMA_ITERATOR(vmi, current->mm, start);

	/* going through each vma to check. */
	for_each_vma_range(vmi, vma, end) {
		if (vma->vm_start > nstart)
			/* unallocated memory found. */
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

	/* going through each vma to update. */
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
 *   1> Unmapping, moving to another location, and shrinking
 *	the size, via munmap() and mremap(), can leave an empty
 *	space, therefore can be replaced with a VMA with a new
 *	set of attributes.
 *   2> Move or expand a different vma into the current location,
 *	via mremap().
 *   3> Modifying sealed VMA via mmap(MAP_FIXED).
 *   4> Size expansion, via mremap(), does not appear to pose any
 *	specific risks to sealed VMAs. It is included anyway because
 *	the use case is unclear. In any case, users can rely on
 *	merging to expand a sealed VMA.
 *
 *   The MM_SEAL_PROT_PKEY:
 *	Seal PROT and PKEY of the address range, in other words,
 *	mprotect() and pkey_mprotect() will be denied if the memory is
 *	sealed with MM_SEAL_PROT_PKEY.
 *
 *	The kernel will remember which seal types are applied, and the
 *	application doesn’t need to repeat all existing seal types in
 *	the next mseal(). Once a seal type is applied, it can’t be
 *	unsealed. Call mseal() on an existing seal type is a no-action,
 *	not a failure.
 *
 *   MM_SEAL_DISCARD_RO_ANON: block some destructive madvice()
 *	behavior, such as MADV_DONTNEED, which can effectively
 *	alter gegion contents by discarding pages, block such
 *	operation if users don't have write access to the memory, and
 *	the memory is anonymous memory.
 *	Setting this implies MM_SEAL_BASE is also set.
 *
 *   The MM_SEAL_SEAL
 *	MM_SEAL_SEAL denies adding a new seal for an VMA.
 *
 *  flags: reserved.
 *
 * return values:
 *  zero: success.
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
	if (types & (MM_SEAL_PROT_PKEY | MM_SEAL_DISCARD_RO_ANON))
		types |= MM_SEAL_BASE;

	if (!can_do_mseal(types, flags))
		return -EINVAL;

	start = untagged_addr(start);
	if (!PAGE_ALIGNED(start))
		return -EINVAL;

	len = PAGE_ALIGN(len_in);
	/* Check to see whether len was rounded up from small -ve to zero. */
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
