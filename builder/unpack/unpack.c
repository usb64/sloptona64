/* The files of a .7z or .rar (or of a .zip packed in a way that browsers cannot read), one after another: libarchive as
 * the page uses it (web/unpack.js). It reads through from_file alone, a piece of the visitor's file at a time, and gives
 * bytes back alone: it is linked without a file system, so there is none it could write into. */
#include <archive.h>
#include <archive_entry.h>
#include <emscripten.h>
#include <errno.h>
#include <locale.h>
#include <stdlib.h>

EM_JS(int, from_file, (double at, void *to, int size), { return Module['fromFile'](at, HEAPU8, to, size); });

static struct archive *a;
static struct archive_entry *entry;
static double file_size, at;
static unsigned char in[1 << 18], out[1 << 20];

static la_ssize_t more(struct archive *x, void *with, const void **bytes) {
    (void)with;
    const double left = file_size - at;
    const int n = left > sizeof in ? (int)sizeof in : (int)left;
    if (n <= 0) return 0;
    if (from_file(at, in, n) != n) { archive_set_error(x, EIO, "the file cannot be read"); return -1; }
    at += n;
    *bytes = in;
    return n;
}
static la_int64_t seek(struct archive *x, void *with, la_int64_t by, int from) {
    (void)x; (void)with;
    const double to = (from == SEEK_SET ? 0 : from == SEEK_CUR ? at : file_size) + (double)by;
    if (!(to >= 0 && to <= file_size)) return ARCHIVE_FATAL;
    at = to;
    return (la_int64_t)to;
}
static la_int64_t skip(struct archive *x, void *with, la_int64_t by) {
    (void)x; (void)with;
    if (by < 0) return 0;
    if ((double)by > file_size - at) by = (la_int64_t)(file_size - at);
    at += (double)by;
    return by;
}

EMSCRIPTEN_KEEPALIVE int unpack_open(double size) {
    setlocale(LC_ALL, "C.UTF-8");
    file_size = size;
    if (!(a = archive_read_new())) return 0;
    archive_read_support_format_7zip(a);
    archive_read_support_format_rar(a);
    archive_read_support_format_rar5(a);
    archive_read_support_format_zip(a);
    archive_read_set_callback_data(a, NULL);        /* (makes the list of inputs one long: without it every seek goes astray) */
    archive_read_set_read_callback(a, more);
    archive_read_set_seek_callback(a, seek);
    archive_read_set_skip_callback(a, skip);
    return archive_read_open1(a) == ARCHIVE_OK;
}
/* 1: at the next file; 2: at something else (a folder, a link), to be passed over; 0: no more; -1: damaged. */
EMSCRIPTEN_KEEPALIVE int unpack_next(void) {
    const int r = archive_read_next_header(a, &entry);
    if (r == ARCHIVE_EOF) return 0;
    if (r != ARCHIVE_OK && r != ARCHIVE_WARN) return -1;
    return archive_entry_filetype(entry) == AE_IFREG && !archive_entry_hardlink(entry) && !archive_entry_symlink(entry) ? 1 : 2;
}
EMSCRIPTEN_KEEPALIVE const char *unpack_name(void) {
    const char *name = archive_entry_pathname_utf8(entry);
    return name ? name : archive_entry_pathname(entry);
}
EMSCRIPTEN_KEEPALIVE double unpack_size(void) { return archive_entry_size_is_set(entry) ? (double)archive_entry_size(entry) : -1; }
EMSCRIPTEN_KEEPALIVE int unpack_locked(void) { return entry && archive_entry_is_encrypted(entry) > 0 ? 1 : a && archive_read_has_encrypted_entries(a) > 0; }
EMSCRIPTEN_KEEPALIVE unsigned char *unpack_bytes(void) { return out; }
/* The file's next bytes, into unpack_bytes(): how many; 0 at its end; below 0: damaged. */
EMSCRIPTEN_KEEPALIVE int unpack_more(void) { return (int)archive_read_data(a, out, sizeof out); }
EMSCRIPTEN_KEEPALIVE const char *unpack_error(void) { return a && archive_error_string(a) ? archive_error_string(a) : ""; }
