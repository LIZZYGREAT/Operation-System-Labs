#include <defs.h>
#include <stdio.h>
#include <syscall.h>
#include <unistd.h>

struct print_buffer {
    char data[CONSOLE_WRITE_MAX];
    size_t used;
    int result;
};

static void
flush_buffer(struct print_buffer *buffer) {
    if (buffer->used != 0 && buffer->result >= 0) {
        int written = sys_console_write(buffer->data, buffer->used);
        buffer->result = written < 0 ? written : buffer->result + written;
        buffer->used = 0;
    }
}

static void
cputch(int c, void *data) {
    struct print_buffer *buffer = data;
    if (buffer->result < 0) {
        return;
    }
    unsigned char byte = c;
    buffer->data[buffer->used++] = byte;
    if (byte == '\n' || buffer->used == sizeof(buffer->data)) {
        flush_buffer(buffer);
    }
}

/* *
 * vcprintf - format a string and writes it to stdout
 *
 * The return value is the number of characters which would be
 * written to stdout.
 *
 * Call this function if you are already dealing with a va_list.
 * Or you probably want cprintf() instead.
 * */
int
vcprintf(const char *fmt, va_list ap) {
    struct print_buffer buffer = { .used = 0, .result = 0 };
    vprintfmt(cputch, &buffer, fmt, ap);
    flush_buffer(&buffer);
    return buffer.result;
}

/* *
 * cprintf - formats a string and writes it to stdout
 *
 * The return value is the number of characters which would be
 * written to stdout.
 * */
int
cprintf(const char *fmt, ...) {
    va_list ap;

    va_start(ap, fmt);
    int cnt = vcprintf(fmt, ap);
    va_end(ap);

    return cnt;
}

/* *
 * cputs- writes the string pointed by @str to stdout and
 * appends a newline character.
 * */
int
cputs(const char *str) {
    struct print_buffer buffer = { .used = 0, .result = 0 };
    char c;
    while ((c = *str ++) != '\0') {
        cputch((unsigned char)c, &buffer);
    }
    cputch('\n', &buffer);
    return buffer.result;
}

