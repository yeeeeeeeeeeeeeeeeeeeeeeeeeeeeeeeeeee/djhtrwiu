/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Secure heap Header.
 *
 * Copyright (C) 2023 MediaTek, Inc.
 */

#ifndef _DMABUF_SECURE_HEAP_H_
#define _DMABUF_SECURE_HEAP_H_

struct secure_buffer {
	struct dma_heap		*heap;
	size_t			size;

	u64			secure_address; /* A reference to a buffer within the TEE */
};

struct secure_heap {
	const char		*name;

	const struct secure_heap_ops *ops;

	struct cma		*cma;
	unsigned long		cma_paddr;
	unsigned long		cma_size;

	void			*priv_data;
};

struct secure_heap_ops {
	int	(*heap_init)(struct secure_heap *sec_heap);

	int	(*memory_alloc)(struct secure_heap *sec_heap, struct secure_buffer *sec_buf);
	void	(*memory_free)(struct secure_heap *sec_heap, struct secure_buffer *sec_buf);

	/* Protect/unprotect the memory */
	int	(*secure_the_memory)(struct secure_heap *sec_heap, struct secure_buffer *sec_buf);
	void	(*unsecure_the_memory)(struct secure_heap *sec_heap, struct secure_buffer *sec_buf);
};

int secure_heap_add(struct secure_heap *sec_heap);

#endif
