/* FDict: VFS chi doc phuc vu 14 file espeak-ng-data nhung trong app (flash, doc qua cache MMU).
 * Khong ghi LittleFS, khong co thao tac SPI flash (tat cache) -> goi an toan tu task co stack o PSRAM
 * (spi_flash assert esp_task_stack_is_sane_cache_disabled() neu task stack PSRAM doc/ghi LittleFS). */
#include "fd_espeak_data.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "esp_vfs.h"
#include "esp_vfs_ops.h"
#include "freertos/FreeRTOS.h"

#define FD_ESPK_MAX_FDS 6

typedef struct {
    const fd_espeak_file_t *f;   /* NULL = trong */
    size_t pos;
} slot_t;

typedef struct {
    DIR dir;                     /* phai dung dau (VFS ghi dd_vfs_idx) */
    char path[48];               /* thu muc, tuong doi, khong co '/' dau/cuoi ("" = goc) */
    size_t next;                 /* chi so file tiep theo trong bang */
    struct dirent ent;
} vdir_t;

static slot_t s_fds[FD_ESPK_MAX_FDS];
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static bool s_mounted;

static const char *rel(const char *path)
{
    while (*path == '/') path++;
    return path;
}

/* Do dai path bo '/' cuoi. */
static size_t rel_len(const char *p)
{
    size_t n = strlen(p);
    while (n && p[n - 1] == '/') n--;
    return n;
}

static const fd_espeak_file_t *find_file(const char *path)
{
    const char *p = rel(path);
    size_t n = rel_len(p), cnt = 0;
    const fd_espeak_file_t *t = fd_espeak_data_files(&cnt);
    for (size_t i = 0; i < cnt; i++) {
        if (strlen(t[i].path) == n && !strncmp(t[i].path, p, n)) return &t[i];
    }
    return NULL;
}

static bool is_dir(const char *path)
{
    const char *p = rel(path);
    size_t n = rel_len(p), cnt = 0;
    if (!n) return true;
    const fd_espeak_file_t *t = fd_espeak_data_files(&cnt);
    for (size_t i = 0; i < cnt; i++) {
        if (!strncmp(t[i].path, p, n) && t[i].path[n] == '/') return true;
    }
    return false;
}

static int v_open(void *ctx, const char *path, int flags, int mode)
{
    (void)ctx;
    (void)mode;
    if ((flags & O_ACCMODE) != O_RDONLY) { errno = EROFS; return -1; }
    const fd_espeak_file_t *f = find_file(path);
    if (!f) { errno = is_dir(path) ? EISDIR : ENOENT; return -1; }
    int fd = -1;
    portENTER_CRITICAL(&s_mux);
    for (int i = 0; i < FD_ESPK_MAX_FDS; i++) {
        if (!s_fds[i].f) { s_fds[i].f = f; s_fds[i].pos = 0; fd = i; break; }
    }
    portEXIT_CRITICAL(&s_mux);
    if (fd < 0) errno = ENFILE;
    return fd;
}

static slot_t *get(int fd)
{
    if (fd < 0 || fd >= FD_ESPK_MAX_FDS || !s_fds[fd].f) { errno = EBADF; return NULL; }
    return &s_fds[fd];
}

static ssize_t v_read(void *ctx, int fd, void *dst, size_t size)
{
    (void)ctx;
    slot_t *s = get(fd);
    if (!s) return -1;
    size_t len = (size_t)(s->f->end - s->f->start);
    size_t n = s->pos < len ? len - s->pos : 0;
    if (n > size) n = size;
    memcpy(dst, s->f->start + s->pos, n);
    s->pos += n;
    return (ssize_t)n;
}

static ssize_t v_pread(void *ctx, int fd, void *dst, size_t size, off_t offset)
{
    (void)ctx;
    slot_t *s = get(fd);
    if (!s) return -1;
    if (offset < 0) { errno = EINVAL; return -1; }
    size_t len = (size_t)(s->f->end - s->f->start), off = (size_t)offset;
    size_t n = off < len ? len - off : 0;
    if (n > size) n = size;
    memcpy(dst, s->f->start + off, n);
    return (ssize_t)n;
}

static off_t v_lseek(void *ctx, int fd, off_t off, int whence)
{
    (void)ctx;
    slot_t *s = get(fd);
    if (!s) return -1;
    off_t len = (off_t)(s->f->end - s->f->start), base = 0;
    if (whence == SEEK_CUR) base = (off_t)s->pos;
    else if (whence == SEEK_END) base = len;
    else if (whence != SEEK_SET) { errno = EINVAL; return -1; }
    off_t np = base + off;
    if (np < 0) { errno = EINVAL; return -1; }
    s->pos = (size_t)np;
    return np;
}

static int v_close(void *ctx, int fd)
{
    (void)ctx;
    slot_t *s = get(fd);
    if (!s) return -1;
    portENTER_CRITICAL(&s_mux);
    s->f = NULL;
    s->pos = 0;
    portEXIT_CRITICAL(&s_mux);
    return 0;
}

static void fill_stat(struct stat *st, const fd_espeak_file_t *f)
{
    memset(st, 0, sizeof(*st));
    if (f) {
        st->st_mode = S_IFREG | 0444;
        st->st_size = (off_t)(f->end - f->start);
    } else {
        st->st_mode = S_IFDIR | 0555;
    }
}

static int v_fstat(void *ctx, int fd, struct stat *st)
{
    (void)ctx;
    slot_t *s = get(fd);
    if (!s) return -1;
    fill_stat(st, s->f);
    return 0;
}

static int v_stat(void *ctx, const char *path, struct stat *st)
{
    (void)ctx;
    const fd_espeak_file_t *f = find_file(path);
    if (!f && !is_dir(path)) { errno = ENOENT; return -1; }
    fill_stat(st, f);
    return 0;
}

static DIR *v_opendir(void *ctx, const char *name)
{
    (void)ctx;
    if (find_file(name) || !is_dir(name)) { errno = ENOENT; return NULL; }
    const char *p = rel(name);
    size_t n = rel_len(p);
    if (n >= sizeof(((vdir_t *)0)->path)) { errno = ENAMETOOLONG; return NULL; }
    vdir_t *d = calloc(1, sizeof(*d));
    if (!d) { errno = ENOMEM; return NULL; }
    memcpy(d->path, p, n);
    d->path[n] = 0;
    return &d->dir;
}

/* Ten con truc tiep cua thu muc d tu file i: [*a, *a + *len), *dir = la thu muc con. */
static bool child_of(const vdir_t *d, const char *fp, const char **a, size_t *len, bool *dir)
{
    size_t n = strlen(d->path);
    if (n) {
        if (strncmp(fp, d->path, n) || fp[n] != '/') return false;
        fp += n + 1;
    }
    const char *sl = strchr(fp, '/');
    *a = fp;
    *len = sl ? (size_t)(sl - fp) : strlen(fp);
    *dir = sl != NULL;
    return *len > 0;
}

static struct dirent *v_readdir(void *ctx, DIR *pdir)
{
    (void)ctx;
    vdir_t *d = (vdir_t *)pdir;
    size_t cnt = 0;
    const fd_espeak_file_t *t = fd_espeak_data_files(&cnt);
    while (d->next < cnt) {
        size_t i = d->next++;
        const char *a;
        size_t len;
        bool sub;
        if (!child_of(d, t[i].path, &a, &len, &sub)) continue;
        bool dup = false;   /* thu muc con da liet ke qua file truoc */
        for (size_t j = 0; j < i && !dup; j++) {
            const char *b;
            size_t lb;
            bool sb;
            if (child_of(d, t[j].path, &b, &lb, &sb) && lb == len && !strncmp(a, b, len)) dup = true;
        }
        if (dup || len >= sizeof(d->ent.d_name)) continue;
        memset(&d->ent, 0, sizeof(d->ent));
        d->ent.d_ino = (ino_t)(i + 1);
        d->ent.d_type = sub ? DT_DIR : DT_REG;
        memcpy(d->ent.d_name, a, len);
        d->ent.d_name[len] = 0;
        return &d->ent;
    }
    return NULL;
}

static int v_closedir(void *ctx, DIR *pdir)
{
    (void)ctx;
    free(pdir);
    return 0;
}

static const esp_vfs_dir_ops_t s_dir_ops = {
    .stat_p = v_stat,
    .opendir_p = v_opendir,
    .readdir_p = v_readdir,
    .closedir_p = v_closedir,
};

static const esp_vfs_fs_ops_t s_ops = {
    .lseek_p = v_lseek,
    .read_p = v_read,
    .pread_p = v_pread,
    .open_p = v_open,
    .close_p = v_close,
    .fstat_p = v_fstat,
    .dir = &s_dir_ops,
};

esp_err_t fd_espeak_vfs_mount(const char *base_path)
{
    if (s_mounted) return ESP_OK;
    esp_err_t e = esp_vfs_register_fs(base_path, &s_ops,
                                      ESP_VFS_FLAG_CONTEXT_PTR | ESP_VFS_FLAG_READONLY_FS | ESP_VFS_FLAG_STATIC, NULL);
    if (e == ESP_OK) s_mounted = true;
    return e;
}
