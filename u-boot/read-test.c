// SPDX-License-Identifier: GPL-2.0-only
/* Mock only the block device and the macros used by fs_devread(). */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint64_t lbaint_t;
enum { BLOCK = 4096 };
struct blk_desc {
	unsigned blksz;
	int log2blksz;
};
struct disk_partition {
	lbaint_t start, size;
};

static unsigned char storage[6 * BLOCK];
static unsigned calls, fail_at;

static lbaint_t blk_dread(struct blk_desc *blk, lbaint_t first,
			  lbaint_t count, void *dst)
{
	assert(blk->blksz == BLOCK && first >= 1 && first + count <= 5);
	if (++calls == fail_at) {
		memset(dst, 0, count * BLOCK);
		return 0;
	}
	memcpy(dst, storage + first * BLOCK, count * BLOCK);
	return count;
}

#define ALLOC_CACHE_ALIGN_BUFFER(type, name, count) type name[count]
#define min(a, b) ((a) < (b) ? (a) : (b))
#define log_err(...) ((void)0)
#define log_debug(...) ((void)0)
#include "fs_devread.inc"

static int read_case(int offset, int length, unsigned failure)
{
	struct blk_desc blk = { .blksz = BLOCK, .log2blksz = 12 };
	struct disk_partition part = { .start = 1, .size = 4 };
	char buf[3 * BLOCK];
	int ok;

	calls = 0;
	fail_at = failure;
	memset(buf, 0x5a, sizeof(buf));
	ok = fs_devread(&blk, &part, 0, offset, length, buf);
	if (failure)
		return !ok && calls == failure;
	return ok && !memcmp(buf, storage + BLOCK + offset, length);
}

int main(void)
{
	unsigned i;

	for (i = 0; i < sizeof(storage); i++)
		storage[i] = (i * 17 + i / BLOCK) % 251;

	if (!read_case(0, 128, 0) || !read_case(0, 2 * BLOCK, 0) ||
	    !read_case(37, 2 * BLOCK, 0)) {
		puts("Incorrect data on a normal read");
		return 1;
	}
	if (!read_case(0, 128, 1)) {
		puts("Small read failed to report a block error");
		return 1;
	}
	for (i = 1; i <= 3; i++) {
		if (!read_case(37, 2 * BLOCK, i)) {
			printf("Read did not stop at transfer %u\n", i);
			return 1;
		}
	}
	if (!read_case(0, 128, 0)) {
		puts("Retry failed");
		return 1;
	}
	puts("PASS fs_devread: contents, sub-block error, three transfer errors and retry");
	return 0;
}
