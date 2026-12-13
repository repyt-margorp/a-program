#define _POSIX_C_SOURCE 200809L
#include "file.h"
#include "module.h"
#include "memory.h"
#include "store.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int ir_file_read(const char *path, unsigned char **bytes, size_t *size, struct ir_diagnostic *diagnostic)
{
	struct ir_diagnostic local = {0}; if (!diagnostic) diagnostic = &local;
	*diagnostic = (struct ir_diagnostic){0};
	if (!bytes || !size) return 0;
	FILE *file = path ? fopen(path, "rb") : NULL;
	if (!file) { diagnostic->message = "cannot read input"; return 0; }
	unsigned char *data = NULL; size_t length = 0, capacity = 0; int result = 0;
	for (;;) {
		if (length > SIZE_MAX - 4096 || !ir_reserve((void **)&data, &capacity, length + 4096, 1)) goto done;
		size_t got = fread(data + length, 1, capacity - length, file); length += got;
		if (!got) break;
	}
	if (ferror(file)) goto done;
	int closed = fclose(file); file = NULL;
	if (closed) goto done;
	*bytes = data; *size = length; data = NULL; result = 1;
done:
	if (file) fclose(file);
	free(data);
	if (!result) diagnostic->message = "input allocation or read failure";
	return result;
}

int ir_file_save(const char *path, const void *state,
	int (*write)(FILE *, const void *, struct ir_diagnostic *), struct ir_diagnostic *diagnostic)
{
	struct ir_diagnostic local = {0}; if (!diagnostic) diagnostic = &local;
	*diagnostic = (struct ir_diagnostic){0};
	if (!path || !write || strlen(path) > SIZE_MAX - 16) { diagnostic->message = "invalid output path"; return 0; }
	size_t length = strlen(path); char *temporary = ir_malloc(length + 16);
	if (!temporary) { diagnostic->message = "allocation failure"; return 0; }
	memcpy(temporary, path, length); memcpy(temporary + length, ".tmpXXXXXX", 11);
	int descriptor = mkstemp(temporary);
	FILE *file = descriptor >= 0 ? fdopen(descriptor, "wb") : NULL;
	int result = 0;
	if (file) {
		int written = write(file, state, diagnostic), closed = fclose(file);
		result = written && !closed && !rename(temporary, path);
	} else if (descriptor >= 0) close(descriptor);
	if (!result) {
		if (descriptor >= 0) unlink(temporary);
		if (!diagnostic->message) diagnostic->message = "output failure";
	}
	free(temporary); return result;
}
