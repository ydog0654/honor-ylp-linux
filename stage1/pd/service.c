// SPDX-License-Identifier: GPL-2.0-only
/* One memory-only namespace per service lifetime. Reuse the pinned argument
 * codec, operations, handles and listener2 without exporting its private ABI. */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include "service.h"
#include "registry.c"

#define BASE "/mnt/vendor/persist/sensors/registry"
#define CFG "/vendor/etc/sensors/"
#define PRODUCT "/proc/device-tree/honor_sensor_info/product_name"
#define VERSION BASE "/sns_reg_version"
#define GROUP_TMP ROOT "/fstempfile"
#define LIMIT 512
static struct blob pool[LIMIT];
static unsigned char *owned[LIMIT];
static struct session service = { .files = pool, .sequence = 64, .scratch = 1 };
static uint32_t prop, prop_refs;
static unsigned versions, configs, lists, ctrl_calls, prop_calls, other_errors;
static unsigned ncall, miss, unsupported, marker, subtype, groups, indexes, writes;
static struct {
	char target[NAME_CAP];
	uint32_t handle, length;
	int opened, failed;
	unsigned char data[MAX_DATA];
} change;

static bool prefix(const char *s, const char *p)
{
	return !strncmp(s, p, strlen(p));
}

static int exact(FILE *f, void *p, size_t n)
{
	return fread(p, 1, n, f) == n;
}

static int load_entries(FILE *f)
{
	char magic[8];
	uint32_t count;
	if (!exact(f, magic, 8) || memcmp(magic, "YLPSPD3\0", 8) ||
	    !exact(f, &count, 4) || !count || count > LIMIT)
		return -EINVAL;
	for (uint32_t j = 0; j < count; j++) {
		uint32_t item[3];
		if (!exact(f, item, sizeof(item)) || !item[0] || item[0] >= NAME_CAP ||
		    !item[1] || item[1] > MAX_DATA)
			return -EINVAL;
		char *name = calloc(item[0] + 1, 1);
		unsigned char *bytes = malloc(item[1]);
		if (!name || !bytes)
			return -ENOMEM;
		if (!exact(f, name, item[0]) || !exact(f, bytes, item[1]) ||
		    strlen(name) != item[0] || lookup(&service, name) || strstr(name, "..") ||
		    !(prefix(name, CFG) || prefix(name, BASE "/") || !strcmp(name, PRODUCT)))
			return -EINVAL;
		pool[j] = (struct blob){name, bytes, item[1], item[2]};
		owned[j] = bytes;
		service.count++;
	}
	const struct blob *product = lookup(&service, PRODUCT);
	if (fgetc(f) != EOF || ferror(f) || !product || product->length != 4 ||
	    memcmp(product->data, "YLP\0", 4) || !lookup(&service, CFG "sns_reg_config") ||
	    !lookup(&service, CFG "config/json.lst") || !lookup(&service, INDEX))
		return -EINVAL;
	const struct blob *config = lookup(&service, CFG "sns_reg_config");
	const struct blob *version = lookup(&service, VERSION);
	const unsigned char *lf = memchr(config->data, '\n', config->length);
	int match = version && lf && version->length == (size_t)(lf - config->data) &&
		    !memcmp(config->data, version->data, version->length);
	fprintf(stderr, "snapshot entries=%u subtype=YLP version_line_match=%d\n", count, match);
	return 0;
}

int snapshot_load(const char *file)
{
	struct stat st;
	int fd = open(file, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (fd < 0)
		return -errno;
	if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size > (8 << 20)) {
		close(fd);
		return -EINVAL;
	}
	FILE *f = fdopen(fd, "rb");
	if (!f) {
		close(fd);
		return -errno;
	}
	int rc = load_entries(f);
	fclose(f);
	return rc;
}

static const char *const gyro_suffix[] = { YLP_GYRO_SUFFIXES };
static struct blob *gyro_groups[YLP_GYRO_GROUPS];

static bool gyro_snapshot(void)
{
	for (unsigned i = 0; i < YLP_GYRO_GROUPS; i++) {
		char name[NAME_CAP];
		snprintf(name, sizeof(name), ROOT "/sns_gyro_cal_persist_s0%s", gyro_suffix[i]);
		gyro_groups[i] = NULL;
		for (unsigned j = 0; j < service.count; j++) {
			if (!strcmp(pool[j].name, name)) {
				gyro_groups[i] = &pool[j];
				break;
			}
		}
		if (!gyro_groups[i])
			return false;
	}
	return true;
}

static bool gyro_ready(void)
{
	if (!service.module_refs || service.marker.length != 3 || service.temporary.name ||
	    change.opened || change.length || service.directory)
		return false;
	for (unsigned i = 0; i < 16; i++)
		if (service.fd[i].file)
			return false;
	return true;
}

/* One listener thread. Stop delegation while any file transaction is live. */
int gyro_prepare(struct fastrpc_ylp_next *next, const struct fastrpc_invoke *msg)
{
	static int available = -1;

	if (available < 0) {
		available = gyro_snapshot();
		fprintf(stderr, "gyro registry snapshot=%d\n", available);
	}
	if (!available || !gyro_ready())
		return 0;
	next->invoke = *msg;
	next->sequence = service.sequence;
	next->apps_std = service.service;
	next->calls = 0;
	return 1;
}

static int control_call(struct args *a)
{
	unsigned char *r = a->o[0].p;
	if (a->method == 0 && shape(a, 2, 2, 8, 8)) {
		const char *name = str_arg(a, 1, 0);
		if (name && !strcmp(name, "sns_registry")) {
			if (u32(a->i[0].p+4) > a->o[1].n)
				return BAD;
			if (!prop_refs++)
				prop = ++service.sequence;
			set32(r, prop);
			return 0;
		}
	}
	if (a->method == 1 && shape(a, 1, 2, 8, 4) && prop_refs &&
	    u32(a->i[0].p) == prop && u32(a->i[0].p+4) <= a->o[1].n) {
		prop_refs--;
		return 0;
	}
	return remote(&service, a);
}

static int property(struct args *a)
{
	if (a->method || !shape(a, 2, 1, 8, 92) || !str_arg(a, 1, 0))
		return BAD;
	uint32_t n = u32(a->i[0].p + 4);
	/* No Android properties on Linux. Preserve the skeleton's empty default.
	 * unpack already zeroes output. Do not substitute any hardware facts. */
	return n >= 92 && n <= a->o[0].n ? 0 : BAD;
}

static bool group_path(const char *dst)
{
	return prefix(dst, ROOT "/") && dst[sizeof(ROOT)] &&
	       !strchr(dst + sizeof(ROOT), '/') && strcmp(dst, MARKER) &&
	       strcmp(dst, GROUP_TMP);
}

static int replace_ram(const char *dst, const unsigned char *src, uint32_t length)
{
	if (!length || length > MAX_DATA)
		return EINVAL;
	for (unsigned j = 0; j < service.count; j++) {
		struct blob *b = &pool[j];
		if (strcmp(b->name, dst))
			continue;
		/* Count accepted saves as before, even when the value is unchanged. */
		if (b->length == length && !memcmp(b->data, src, length)) {
			writes++;
			return 0;
		}
		unsigned char *data = malloc(length);
		if (!data)
			return ENOMEM;
		memcpy(data, src, length);
		free(owned[j]);
		owned[j] = data;
		b->data = data;
		b->length = length;
		writes++;
		return 0;
	}
	return ENOENT;
}

/* A normal NEXT2 may return in the middle of an offloaded save. Import
 * the exact cursor before dispatch or FETCH. Never submit the earlier replies.
 */
int gyro_import(const struct fastrpc_ylp_next *next)
{
	/* Reserve the import destination before sleep. No fallible allocation
	 * after the remote peer has already received a successful rename.
	 */
	static unsigned char imported[YLP_GYRO_GROUPS][YLP_GYRO_BYTES];

	if (!gyro_ready() || next->apps_std != service.service ||
	    next->sequence < service.sequence || next->opened > 1 ||
	    next->temp.length > YLP_GYRO_BYTES)
		return -EPROTO;
	unsigned mask = 0;
	for (unsigned i = 0; i < YLP_GYRO_GROUPS; i++) {
		const struct fastrpc_ylp_blob *b = &next->groups[i];

		if (!b->length)
			continue;
		if (b->length > YLP_GYRO_BYTES || !gyro_groups[i])
			return -EPROTO;
		mask |= 1u << i;
	}
	for (unsigned i = 0; i < YLP_GYRO_GROUPS; i++) {
		if (!(mask & (1u << i)))
			continue;
		struct blob *dst = gyro_groups[i];
		const struct fastrpc_ylp_blob *b = &next->groups[i];
		unsigned j = dst - pool;
		writes++;
		if (dst->length == b->length && !memcmp(dst->data, b->data, b->length))
			continue;
		memcpy(imported[i], b->data, b->length);
		free(owned[j]);
		owned[j] = NULL;
		dst->data = imported[i];
		dst->length = b->length;
	}
	service.sequence = next->sequence;
	if (next->opened || next->temp.length) {
		uint32_t n = next->temp.length;
		memcpy(service.temp_data, next->temp.data, n);
		service.temporary = (struct blob){ TMPFILE, service.temp_data, n, 0 };
		if (next->opened)
			service.fd[0] = (struct cursor){ &service.temporary, n,
							 service.sequence, INDEX_TMP };
	}
	fprintf(stderr, "gyro registry imported calls=%u groups=%#x scratch=%u open=%u\n",
		next->calls, mask, next->temp.length, next->opened);
	return 0;
}

static struct cursor *temp_writer(void)
{
	for (unsigned j = 0; j < 16; j++)
		if (service.fd[j].file == &service.temporary)
			return &service.fd[j];
	return NULL;
}

/* SP4 passes the parent of ROOT as the scratch directory even for groups.
 * Keep the earlier ROOT-local form separate. Consume each closed write once,
 * including failed replacements, without ever resolving a host path. */
static int rename_ram(struct args *a)
{
	const char *src = str_arg(a, 1, 4), *dst = str_arg(a, 2, 8);

	if (!src)
		return BAD;
	if (!strcmp(src, GROUP_TMP)) {
		if (change.opened || strcmp(change.target, src) || !change.length)
			return EROFS;
		uint32_t length = change.length;
		change.length = 0;
		if (!dst || !group_path(dst))
			return EROFS;
		return replace_ram(dst, change.data, length);
	}
	if (strcmp(src, TMPFILE) || temp_writer() || !service.temporary.length)
		return EROFS;
	uint32_t length = service.temporary.length;
	if (dst && !strcmp(dst, INDEX) && !change.opened && !change.length) {
		const struct blob *old = lookup(&service, INDEX);
		if (!old || old->length != length || memcmp(old->data, service.temp_data, length))
			return files(&service, a);
		service.temporary = (struct blob){};
		return 0;
	}
	service.temporary = (struct blob){};
	if (!dst || change.opened || change.length)
		return EROFS;
	if (strcmp(dst, VERSION) && !group_path(dst))
		return EROFS;
	return replace_ram(dst, service.temp_data, length);
}

#ifdef YLP_CAMERA_OBSERVE
/* Called by the single listener only after files() returned ENOENT.
 * Record a failed lookup, never the filename or a claim about ownership. */
static void camera_miss(struct args *a)
{
	static const char dir[] = "/vendor/lib64/camera/";
	static bool seen[32];
	const char *path;

	switch (a->method) {
	case 0:
	case 19:
		/* file_open() has already validated the environment and r/rb. */
		path = a->method == 19 ? str_arg(a, 3, 8) : str_arg(a, 1, 0);
		break;
	case 31:
		if (!shape(a, 2, 1, 8, 96) || u32(a->i[0].p) != 31)
			return;
		path = str_arg(a, 1, 4);
		break;
	default:
		return;
	}
	if (seen[a->method] || !path || !prefix(path, dir))
		return;
	const char *leaf = path + sizeof(dir) - 1;
	size_t len = strlen(leaf);
	if (len <= 3 || strchr(leaf, '/') || strcmp(leaf + len - 3, ".pb"))
		return;
	seen[a->method] = true;
	fprintf(stderr, "ylp-camera-pd miss method=%u\n", a->method);
}
#endif

/* Firmware safe-write uses one temporary sibling followed by close/rename.
 * Support existing registry groups and direct version/index fallback, never
 * allow a request to create a host file or replace vendor and FDT inputs. */
static int standard(struct args *a)
{
	if ((a->method == 19 || a->method == 0) &&
	    (a->method == 19 ? shape(a, 5, 1, 16, 4) : shape(a, 3, 1, 8, 4))) {
		int n = a->method == 19 ? 2 : 0;
		const char *path = str_arg(a, n+1, 4*n);
		const char *mode = str_arg(a, n+2, 4*n+4);
		if (!path || !mode)
			return BAD;
		if (n) {
			const char *env = str_arg(a, 1, 0), *sep = str_arg(a, 2, 4);
			if (!env || !sep || strcmp(env, PATH_ENV) || strcmp(sep, ";"))
				return UNSUPPORTED;
		}
		if (!strcmp(mode, "w") || !strcmp(mode, "wb")) {
			if (!strcmp(path, MARKER))
				return files(&service, a);
			if (change.opened || temp_writer())
				return EBUSY;
			if (!strcmp(path, TMPFILE)) {
				int rc = files(&service, a);
				if (rc)
					service.temporary = (struct blob){};
				return rc;
			}
			if (service.marker.length != 3 || strlen(path) >= NAME_CAP ||
			    (strcmp(path, GROUP_TMP) &&
			     (!(group_path(path) || !strcmp(path, VERSION) ||
			        !strcmp(path, INDEX)) || !lookup(&service, path))))
				return EROFS;
			strcpy(change.target, path);
			change.handle = ++service.sequence;
			change.length = 0;
			change.opened = 1;
			change.failed = 0;
			set32(a->o[0].p, change.handle);
			return 0;
		}
	}
	if (change.opened && a->ni && a->i[0].n >= 4 &&
	    u32(a->i[0].p) == change.handle) {
		if (a->method == 5) {
			if (change.failed || !shape(a, 2, 1, 8, 8)) {
				change.failed = 1;
				return BAD;
			}
			uint32_t n = u32(a->i[0].p+4);
			if (n > a->i[1].n || n > MAX_DATA - change.length) {
				change.failed = 1;
				return EFBIG;
			}
			memcpy(change.data + change.length, a->i[1].p, n);
			change.length += n;
			set32(a->o[0].p, n);
			return 0;
		}
		if (a->method == 3 && shape(a, 1, 0, 4, 0)) {
			change.opened = 0;
			if (change.failed) {
				change.length = 0;
				return EIO;
			}
			if (!strcmp(change.target, GROUP_TMP))
				return 0;
			int rc = replace_ram(change.target, change.data, change.length);
			change.length = 0;
			if (!rc && !strcmp(change.target, INDEX))
				service.saved_index = (struct blob){};
			return rc;
		}
		return UNSUPPORTED;
	}
	if ((a->method == 5 || a->method == 3) && a->ni && a->i[0].n >= 4) {
		struct cursor *f = temp_writer();
		if (f && f->handle == u32(a->i[0].p)) {
			if (a->method == 3) {
				int rc = files(&service, a);
				if (!rc && !service.temporary.length)
					service.temporary = (struct blob){};
				return rc;
			}
			if (!service.temporary.name)
				return EIO;
			int rc = files(&service, a);
			if (rc) {
				service.temporary = (struct blob){};
				f->pos = 0;
			}
			return rc;
		}
	}
	if (a->method == 31 && shape(a, 3, 0, 12, 0) && u32(a->i[0].p) == 33)
		return rename_ram(a);
	if (a->method == 4 && shape(a, 1, 2, 8, 8)) {
		for (unsigned j = 0; j < 16; j++) {
			const struct cursor *f = &service.fd[j];
			if (f->file && f->handle == u32(a->i[0].p)) {
				int rc = files(&service, a);
				if (!rc && u32(a->o[0].p)) {
					const char *name = f->file->name;
					subtype += !strcmp(name, PRODUCT);
					groups += prefix(name, ROOT "/") && strcmp(name, MARKER);
					indexes += !strcmp(name, INDEX);
					versions += !strcmp(name, VERSION);
					lists += !strcmp(name, CFG "config/json.lst");
					configs += prefix(name, CFG "config/") &&
						   strcmp(name, CFG "config/json.lst");
				}
				return rc;
			}
		}
	}
#ifdef YLP_CAMERA_OBSERVE
	int rc = files(&service, a);
	if (rc == ENOENT)
		camera_miss(a);
	return rc;
#else
	return files(&service, a);
#endif
}

void counts(void)
{
	fprintf(stderr, "files calls=%u subtype_reads=%u dir=%u index_reads=%u group_reads=%u ram_changes=%u missing=%u unsupported=%u\n",
		ncall, subtype, marker, indexes, groups, writes, miss, unsupported);
	fprintf(stderr, "progress control=%u properties=%u version_reads=%u list_reads=%u config_reads=%u errors_other=%u std_refs=%u prop_refs=%u\n",
		ctrl_calls, prop_calls, versions, lists, configs, other_errors,
		service.module_refs, prop_refs);
}

int answer(struct exchange *x)
{
	struct args a = {};
	uint32_t h = x->current.handle;
	int rc = unpack(x, &a);
	const char *kind = "decode";
	if (!rc) {
		if (!h) {
			kind = "control";
			ctrl_calls++;
			rc = control_call(&a);
		} else if (service.module_refs && h == service.service) {
			kind = "files";
			rc = standard(&a);
		} else if (prop_refs && h == prop) {
			kind = "property";
			prop_calls++;
			rc = property(&a);
		} else {
			kind = "unknown";
			rc = UNSUPPORTED;
		}
	}
	if (rc)
		x->reply_size = 0;
	ncall++;
	bool important = (!marker && service.marker.length == 3);
	if (rc == ENOENT)
		important |= !miss++;
	else if (rc == UNSUPPORTED)
		important |= !unsupported++;
	else if (rc)
		important |= !other_errors++;
	marker = service.marker.length == 3;
	if (important || ncall == 1 || !(ncall % 128)) {
		fprintf(stderr, "dispatch class=%s method=%u rc=%d\n", kind, a.method, rc);
		counts();
	}
	return rc;
}
