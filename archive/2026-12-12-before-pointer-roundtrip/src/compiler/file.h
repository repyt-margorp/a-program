#ifndef __FILE_H__
#define __FILE_H__

#include <stddef.h>
#include <stdio.h>

struct ir_diagnostic;
/* Read/close before returning malloc-owned bytes. Failure preserves outputs. */
int ir_file_read(const char *, unsigned char **, size_t *, struct ir_diagnostic *);
/* Stage beside destination; publish only after successful write and close. */
int ir_file_save(const char *, const void *,
	int (*write)(FILE *, const void *, struct ir_diagnostic *), struct ir_diagnostic *);

#endif
