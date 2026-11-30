#ifndef __KERN_MM_KMALLOC_H__
#define __KERN_MM_KMALLOC_H__

#include <defs.h>

#define KMALLOC_MAX_ORDER 10

void kmalloc_init(void);

void *kmalloc(size_t n);
void kfree(void *objp);

size_t kallocated(void);
// Small-allocation pages retained by SLOB, including currently free blocks.
size_t kmalloc_heap_pages(void);

#endif /* !__KERN_MM_KMALLOC_H__ */
