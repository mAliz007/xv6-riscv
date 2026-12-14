#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <stdint.h>
#include <stdarg.h>

// Raw xv6 syscalls provided by user/usys.o
extern char *sys_sbrk(int, int);
extern int pause(int);
extern int uptime(void);
extern int setraw(int);
extern int main(int argc, char **argv);

// Entry point for xv6 ELF loader
void
start(int argc, char **argv)
{
  int r = main(argc, argv);
  setraw(0);
  exit(r);
}

int errno = 0;

// =========================================================================
// Memory allocator backed by xv6 sys_sbrk(n, SBRK_EAGER=1)
// =========================================================================
typedef struct mem_blk {
  size_t size;
  int free;
  struct mem_blk *next;
} mem_blk_t;

static mem_blk_t *heap_head = NULL;
static mem_blk_t *heap_tail = NULL;

static size_t
align16(size_t n)
{
  return (n + 15) & ~(size_t)15;
}

void *
malloc(size_t size)
{
  if (size == 0)
    size = 16;
  size = align16(size);

  // First-fit search in free list
  for (mem_blk_t *b = heap_head; b; b = b->next) {
    if (b->free && b->size >= size) {
      b->free = 0;
      return (void *)(b + 1);
    }
  }

  size_t total = align16(sizeof(mem_blk_t)) + size;
  char *p = sys_sbrk((int)total, 1);
  if (p == (char *)-1) {
    errno = ENOMEM;
    return NULL;
  }

  mem_blk_t *b = (mem_blk_t *)p;
  b->size = size;
  b->free = 0;
  b->next = NULL;
  if (!heap_head) {
    heap_head = heap_tail = b;
  } else {
    heap_tail->next = b;
    heap_tail = b;
  }
  return (void *)((char *)b + align16(sizeof(mem_blk_t)));
}

void *
calloc(size_t nmemb, size_t size)
{
  size_t total = nmemb * size;
  void *p = malloc(total);
  if (p)
    memset(p, 0, total);
  return p;
}

void
free(void *ptr)
{
  if (!ptr)
    return;
  mem_blk_t *b = (mem_blk_t *)((char *)ptr - align16(sizeof(mem_blk_t)));
  b->free = 1;
}

void *
realloc(void *ptr, size_t size)
{
  if (!ptr)
    return malloc(size);
  if (size == 0) {
    free(ptr);
    return NULL;
  }
  mem_blk_t *b = (mem_blk_t *)((char *)ptr - align16(sizeof(mem_blk_t)));
  if (b->size >= size)
    return ptr;
  void *np = malloc(size);
  if (!np)
    return NULL;
  memcpy(np, ptr, b->size);
  free(ptr);
  return np;
}

// =========================================================================
// Memory & String Functions
// =========================================================================
void *
memcpy(void *dest, const void *src, size_t n)
{
  unsigned char *d = (unsigned char *)dest;
  const unsigned char *s = (const unsigned char *)src;
  while (n--)
    *d++ = *s++;
  return dest;
}

void *
memmove(void *dest, const void *src, size_t n)
{
  unsigned char *d = (unsigned char *)dest;
  const unsigned char *s = (const unsigned char *)src;
  if (d < s) {
    while (n--)
      *d++ = *s++;
  } else if (d > s) {
    d += n;
    s += n;
    while (n--)
      *--d = *--s;
  }
  return dest;
}

void *
memset(void *s, int c, size_t n)
{
  unsigned char *p = (unsigned char *)s;
  while (n--)
    *p++ = (unsigned char)c;
  return s;
}

int
memcmp(const void *s1, const void *s2, size_t n)
{
  const unsigned char *a = (const unsigned char *)s1;
  const unsigned char *b = (const unsigned char *)s2;
  while (n--) {
    if (*a != *b)
      return (int)*a - (int)*b;
    a++;
    b++;
  }
  return 0;
}

void *
memchr(const void *s, int c, size_t n)
{
  const unsigned char *p = (const unsigned char *)s;
  while (n--) {
    if (*p == (unsigned char)c)
      return (void *)p;
    p++;
  }
  return NULL;
}

size_t
strlen(const char *s)
{
  size_t n = 0;
  while (s[n])
    n++;
  return n;
}

char *
strcpy(char *dest, const char *src)
{
  char *r = dest;
  while ((*dest++ = *src++) != 0)
    ;
  return r;
}

char *
strncpy(char *dest, const char *src, size_t n)
{
  size_t i;
  for (i = 0; i < n && src[i]; i++)
    dest[i] = src[i];
  for (; i < n; i++)
    dest[i] = 0;
  return dest;
}

char *
strcat(char *dest, const char *src)
{
  char *p = dest + strlen(dest);
  strcpy(p, src);
  return dest;
}

char *
strncat(char *dest, const char *src, size_t n)
{
  char *p = dest + strlen(dest);
  size_t i;
  for (i = 0; i < n && src[i]; i++)
    p[i] = src[i];
  p[i] = 0;
  return dest;
}

int
strcmp(const char *s1, const char *s2)
{
  while (*s1 && *s1 == *s2) {
    s1++;
    s2++;
  }
  return (unsigned char)*s1 - (unsigned char)*s2;
}

int
strncmp(const char *s1, const char *s2, size_t n)
{
  while (n > 0 && *s1 && *s1 == *s2) {
    s1++;
    s2++;
    n--;
  }
  if (n == 0)
    return 0;
  return (unsigned char)*s1 - (unsigned char)*s2;
}

int
strcasecmp(const char *s1, const char *s2)
{
  while (*s1 && tolower((unsigned char)*s1) == tolower((unsigned char)*s2)) {
    s1++;
    s2++;
  }
  return tolower((unsigned char)*s1) - tolower((unsigned char)*s2);
}

int
strncasecmp(const char *s1, const char *s2, size_t n)
{
  while (n > 0 && *s1 &&
         tolower((unsigned char)*s1) == tolower((unsigned char)*s2)) {
    s1++;
    s2++;
    n--;
  }
  if (n == 0)
    return 0;
  return tolower((unsigned char)*s1) - tolower((unsigned char)*s2);
}

char *
strchr(const char *s, int c)
{
  while (*s) {
    if (*s == (char)c)
      return (char *)s;
    s++;
  }
  return (c == 0) ? (char *)s : NULL;
}

char *
strrchr(const char *s, int c)
{
  const char *last = NULL;
  while (*s) {
    if (*s == (char)c)
      last = s;
    s++;
  }
  if (c == 0)
    return (char *)s;
  return (char *)last;
}

char *
strstr(const char *haystack, const char *needle)
{
  size_t nlen = strlen(needle);
  if (nlen == 0)
    return (char *)haystack;
  for (; *haystack; haystack++) {
    if (*haystack == *needle && strncmp(haystack, needle, nlen) == 0)
      return (char *)haystack;
  }
  return NULL;
}

char *
strdup(const char *s)
{
  size_t n = strlen(s) + 1;
  char *p = (char *)malloc(n);
  if (p)
    memcpy(p, s, n);
  return p;
}

char *
strerror(int errnum)
{
  (void)errnum;
  return "xv6 error";
}

// =========================================================================
// Conversions, Math, Sorting, Process Helpers
// =========================================================================
long
strtol(const char *nptr, char **endptr, int base)
{
  const char *s = nptr;
  while (isspace((unsigned char)*s))
    s++;
  int neg = 0;
  if (*s == '-') {
    neg = 1;
    s++;
  } else if (*s == '+') {
    s++;
  }
  if (base == 0) {
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
      base = 16;
      s += 2;
    } else if (s[0] == '0') {
      base = 8;
      s++;
    } else {
      base = 10;
    }
  } else if (base == 16 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
    s += 2;
  }

  long val = 0;
  while (*s) {
    int d;
    if (*s >= '0' && *s <= '9')
      d = *s - '0';
    else if (*s >= 'a' && *s <= 'z')
      d = *s - 'a' + 10;
    else if (*s >= 'A' && *s <= 'Z')
      d = *s - 'A' + 10;
    else
      break;
    if (d >= base)
      break;
    val = val * base + d;
    s++;
  }
  if (endptr)
    *endptr = (char *)s;
  return neg ? -val : val;
}

unsigned long
strtoul(const char *nptr, char **endptr, int base)
{
  return (unsigned long)strtol(nptr, endptr, base);
}

int
atoi(const char *nptr)
{
  return (int)strtol(nptr, NULL, 10);
}

long
atol(const char *nptr)
{
  return strtol(nptr, NULL, 10);
}

double
atof(const char *nptr)
{
  const char *s = nptr;
  while (isspace((unsigned char)*s))
    s++;
  int neg = 0;
  if (*s == '-') {
    neg = 1;
    s++;
  } else if (*s == '+') {
    s++;
  }
  double val = 0.0;
  while (isdigit((unsigned char)*s)) {
    val = val * 10.0 + (*s - '0');
    s++;
  }
  if (*s == '.') {
    s++;
    double frac = 0.1;
    while (isdigit((unsigned char)*s)) {
      val += (*s - '0') * frac;
      frac *= 0.1;
      s++;
    }
  }
  return neg ? -val : val;
}

int
abs(int j)
{
  return j < 0 ? -j : j;
}

long
labs(long j)
{
  return j < 0 ? -j : j;
}

static unsigned int rng_state = 1;

void
srand(unsigned int seed)
{
  rng_state = seed;
}

int
rand(void)
{
  rng_state = rng_state * 1103515245 + 12345;
  return (int)((rng_state >> 16) & 0x7fff);
}

static void
swap_bytes(unsigned char *a, unsigned char *b, size_t size)
{
  while (size--) {
    unsigned char t = *a;
    *a++ = *b;
    *b++ = t;
  }
}

void
qsort(void *base, size_t nmemb, size_t size,
      int (*compar)(const void *, const void *))
{
  // Simple shellsort: O(n log^2 n), zero stack recursion!
  unsigned char *arr = (unsigned char *)base;
  for (size_t gap = nmemb / 2; gap > 0; gap /= 2) {
    for (size_t i = gap; i < nmemb; i++) {
      for (size_t j = i; j >= gap; j -= gap) {
        unsigned char *a = arr + (j - gap) * size;
        unsigned char *b = arr + j * size;
        if (compar(a, b) > 0)
          swap_bytes(a, b, size);
        else
          break;
      }
    }
  }
}

void
abort(void)
{
  setraw(0);
  fprintf(stderr, "DOOM abort()\n");
  exit(1);
}

int
atexit(void (*func)(void))
{
  (void)func;
  return 0;
}

char *
getenv(const char *name)
{
  if (strcmp(name, "HOME") == 0)
    return "/";
  if (strcmp(name, "DOOMWADDIR") == 0)
    return "/";
  return NULL;
}

int
system(const char *command)
{
  (void)command;
  return -1;
}

int
isatty(int fd)
{
  return fd >= 0 && fd <= 2;
}

int
access(const char *pathname, int mode)
{
  (void)mode;
  int fd = open(pathname, O_RDONLY);
  if (fd < 0)
    return -1;
  close(fd);
  return 0;
}

int
stat(const char *pathname, struct stat *statbuf)
{
  int fd = open(pathname, O_RDONLY);
  if (fd < 0)
    return -1;
  int r = fstat(fd, statbuf);
  close(fd);
  return r;
}

unsigned int
sleep(unsigned int seconds)
{
  pause((int)(seconds * 10));
  return 0;
}

int
usleep(unsigned int usec)
{
  int t = (int)(usec / 100000);
  if (t > 0)
    pause(t);
  return 0;
}

int
gettimeofday(struct timeval *tv, void *tz)
{
  (void)tz;
  if (tv) {
    int t = uptime();
    tv->tv_sec = t / 10;
    tv->tv_usec = (t % 10) * 100000;
  }
  return 0;
}

// =========================================================================
// stdio: FILE*, fopen/fread/fwrite/fseek/ftell/vsnprintf/sscanf
// =========================================================================
#define MAX_FILES 24
static FILE file_pool[MAX_FILES] = {
    {0, 1, 0, 0},
    {1, 1, 0, 0},
    {2, 1, 0, 0},
};
FILE *stdin = &file_pool[0];
FILE *stdout = &file_pool[1];
FILE *stderr = &file_pool[2];

FILE *
fopen(const char *path, const char *mode)
{
  int flags = O_RDONLY;
  int has_r = 0, has_w = 0, has_plus = 0;
  for (const char *m = mode; *m; m++) {
    if (*m == 'r')
      has_r = 1;
    else if (*m == 'w')
      has_w = 1;
    else if (*m == '+')
      has_plus = 1;
  }
  if (has_w) {
    flags = (has_plus ? O_RDWR : O_WRONLY) | O_CREAT | O_TRUNC;
  } else if (has_r && has_plus) {
    flags = O_RDWR;
  } else {
    flags = O_RDONLY;
  }

  // Strip leading "./" since xv6 root has flat filenames like "doom1.wad"
  if (path[0] == '.' && path[1] == '/')
    path += 2;

  int fd = open(path, flags);
  if (fd < 0) {
    errno = ENOENT;
    return NULL;
  }

  for (int i = 3; i < MAX_FILES; i++) {
    if (!file_pool[i].used) {
      file_pool[i].fd = fd;
      file_pool[i].used = 1;
      file_pool[i].eof = 0;
      file_pool[i].err = 0;
      return &file_pool[i];
    }
  }
  close(fd);
  errno = ENOMEM;
  return NULL;
}

int
fclose(FILE *stream)
{
  if (!stream || !stream->used)
    return EOF;
  int r = close(stream->fd);
  if (stream >= &file_pool[3])
    stream->used = 0;
  return r < 0 ? EOF : 0;
}

size_t
fread(void *ptr, size_t size, size_t nmemb, FILE *stream)
{
  if (!stream || size == 0 || nmemb == 0)
    return 0;
  size_t total = size * nmemb;
  size_t got = 0;
  unsigned char *p = (unsigned char *)ptr;
  while (got < total) {
    size_t chunk = total - got;
    if (chunk > 4096)
      chunk = 4096;
    int r = read(stream->fd, p + got, (int)chunk);
    if (r < 0) {
      stream->err = 1;
      break;
    }
    if (r == 0) {
      stream->eof = 1;
      break;
    }
    got += (size_t)r;
  }
  return got / size;
}

size_t
fwrite(const void *ptr, size_t size, size_t nmemb, FILE *stream)
{
  if (!stream || size == 0 || nmemb == 0)
    return 0;
  size_t total = size * nmemb;
  size_t sent = 0;
  const unsigned char *p = (const unsigned char *)ptr;
  while (sent < total) {
    size_t chunk = total - sent;
    if (chunk > 4096)
      chunk = 4096;
    int r = write(stream->fd, p + sent, (int)chunk);
    if (r <= 0) {
      stream->err = 1;
      break;
    }
    sent += (size_t)r;
  }
  return sent / size;
}

int
fseek(FILE *stream, long offset, int whence)
{
  if (!stream)
    return -1;
  int r = lseek(stream->fd, (int)offset, whence);
  if (r < 0)
    return -1;
  stream->eof = 0;
  return 0;
}

long
ftell(FILE *stream)
{
  if (!stream)
    return -1;
  return (long)lseek(stream->fd, 0, SEEK_CUR);
}

int
feof(FILE *stream)
{
  return stream ? stream->eof : 1;
}

int
ferror(FILE *stream)
{
  return stream ? stream->err : 1;
}

void
clearerr(FILE *stream)
{
  if (stream) {
    stream->eof = 0;
    stream->err = 0;
  }
}

int
fflush(FILE *stream)
{
  (void)stream;
  return 0;
}

int
fgetc(FILE *stream)
{
  unsigned char c;
  if (fread(&c, 1, 1, stream) != 1)
    return EOF;
  return (int)c;
}

int
fputc(int c, FILE *stream)
{
  unsigned char ch = (unsigned char)c;
  if (fwrite(&ch, 1, 1, stream) != 1)
    return EOF;
  return ch;
}

int
fputs(const char *s, FILE *stream)
{
  size_t n = strlen(s);
  return fwrite(s, 1, n, stream) == n ? 0 : EOF;
}

char *
fgets(char *s, int size, FILE *stream)
{
  if (size <= 0)
    return NULL;
  int i = 0;
  while (i < size - 1) {
    int c = fgetc(stream);
    if (c == EOF) {
      if (i == 0)
        return NULL;
      break;
    }
    s[i++] = (char)c;
    if (c == '\n')
      break;
  }
  s[i] = 0;
  return s;
}

int
putchar(int c)
{
  return fputc(c, stdout);
}

int
puts(const char *s)
{
  if (fputs(s, stdout) == EOF)
    return EOF;
  return fputc('\n', stdout);
}

int
remove(const char *pathname)
{
  return unlink(pathname);
}

int
rename(const char *oldpath, const char *newpath)
{
  (void)oldpath;
  (void)newpath;
  return -1;
}

// =========================================================================
// Formatted output: vsnprintf / snprintf / sprintf / vfprintf / printf
// =========================================================================
static void
out_char(char *buf, size_t size, size_t *pos, char c)
{
  if (buf && *pos + 1 < size)
    buf[*pos] = c;
  (*pos)++;
}

int
vsnprintf(char *buf, size_t size, const char *fmt, va_list ap)
{
  size_t pos = 0;
  for (const char *p = fmt; *p; p++) {
    if (*p != '%') {
      out_char(buf, size, &pos, *p);
      continue;
    }
    p++;
    int left = 0, zero = 0, width = 0, prec = -1;
    while (*p == '-' || *p == '0' || *p == ' ' || *p == '+') {
      if (*p == '-')
        left = 1;
      if (*p == '0')
        zero = 1;
      p++;
    }
    if (*p == '*') {
      width = va_arg(ap, int);
      p++;
    } else {
      while (isdigit((unsigned char)*p)) {
        width = width * 10 + (*p - '0');
        p++;
      }
    }
    if (*p == '.') {
      p++;
      prec = 0;
      if (*p == '*') {
        prec = va_arg(ap, int);
        p++;
      } else {
        while (isdigit((unsigned char)*p)) {
          prec = prec * 10 + (*p - '0');
          p++;
        }
      }
    }
    int is_long = 0;
    while (*p == 'l' || *p == 'h' || *p == 'z') {
      if (*p == 'l' || *p == 'z')
        is_long++;
      p++;
    }
    if (*p == 0)
      break;

    if (*p == '%') {
      out_char(buf, size, &pos, '%');
    } else if (*p == 'c') {
      char c = (char)va_arg(ap, int);
      out_char(buf, size, &pos, c);
    } else if (*p == 's') {
      const char *s = va_arg(ap, const char *);
      if (!s)
        s = "(null)";
      int len = (int)strlen(s);
      if (prec >= 0 && prec < len)
        len = prec;
      int pad = width > len ? width - len : 0;
      if (!left)
        while (pad-- > 0)
          out_char(buf, size, &pos, ' ');
      for (int i = 0; i < len; i++)
        out_char(buf, size, &pos, s[i]);
      if (left)
        while (pad-- > 0)
          out_char(buf, size, &pos, ' ');
    } else if (*p == 'd' || *p == 'i' || *p == 'u' || *p == 'x' || *p == 'X' ||
               *p == 'p') {
      int is_signed = (*p == 'd' || *p == 'i');
      int base = (*p == 'x' || *p == 'X' || *p == 'p') ? 16 : 10;
      const char *digits = (*p == 'X') ? "0123456789ABCDEF" : "0123456789abcdef";
      unsigned long long uval;
      int neg = 0;

      if (*p == 'p') {
        uval = (unsigned long long)(uintptr_t)va_arg(ap, void *);
      } else if (is_signed) {
        long long sval = is_long ? va_arg(ap, long) : va_arg(ap, int);
        if (sval < 0) {
          neg = 1;
          uval = (unsigned long long)(-sval);
        } else {
          uval = (unsigned long long)sval;
        }
      } else {
        uval = is_long ? va_arg(ap, unsigned long) : va_arg(ap, unsigned int);
      }

      char tmp[32];
      int n = 0;
      if (uval == 0) {
        tmp[n++] = '0';
      } else {
        while (uval > 0 && n < 31) {
          tmp[n++] = digits[uval % base];
          uval /= base;
        }
      }
      int zpad = (prec > n) ? (prec - n) : 0;
      int total_len = n + zpad + (neg ? 1 : 0);
      int pad = width > total_len ? width - total_len : 0;
      char padc = (zero && !left && prec < 0) ? '0' : ' ';
      if (neg && padc == '0') {
        out_char(buf, size, &pos, '-');
        neg = 0;
      }
      if (!left)
        while (pad-- > 0)
          out_char(buf, size, &pos, padc);
      if (neg)
        out_char(buf, size, &pos, '-');
      while (zpad-- > 0)
        out_char(buf, size, &pos, '0');
      while (--n >= 0)
        out_char(buf, size, &pos, tmp[n]);
      if (left)
        while (pad-- > 0)
          out_char(buf, size, &pos, ' ');
    }
  }
  if (buf && size > 0) {
    buf[pos < size ? pos : size - 1] = 0;
  }
  return (int)pos;
}

int
snprintf(char *str, size_t size, const char *fmt, ...)
{
  va_list ap;
  va_start(ap, fmt);
  int r = vsnprintf(str, size, fmt, ap);
  va_end(ap);
  return r;
}

int
sprintf(char *str, const char *fmt, ...)
{
  va_list ap;
  va_start(ap, fmt);
  int r = vsnprintf(str, 4096, fmt, ap);
  va_end(ap);
  return r;
}

int
vfprintf(FILE *stream, const char *fmt, va_list ap)
{
  char buf[1024];
  int n = vsnprintf(buf, sizeof(buf), fmt, ap);
  if (n > 0) {
    size_t w = (size_t)n < sizeof(buf) ? (size_t)n : sizeof(buf) - 1;
    fwrite(buf, 1, w, stream);
  }
  return n;
}

int
fprintf(FILE *stream, const char *fmt, ...)
{
  va_list ap;
  va_start(ap, fmt);
  int r = vfprintf(stream, fmt, ap);
  va_end(ap);
  return r;
}

int
vprintf(const char *fmt, va_list ap)
{
  return vfprintf(stdout, fmt, ap);
}

int
printf(const char *fmt, ...)
{
  va_list ap;
  va_start(ap, fmt);
  int r = vfprintf(stdout, fmt, ap);
  va_end(ap);
  return r;
}

int
sscanf(const char *str, const char *fmt, ...)
{
  va_list ap;
  va_start(ap, fmt);
  int count = 0;
  const char *s = str;
  const char *f = fmt;

  while (*f && *s) {
    if (isspace((unsigned char)*f)) {
      while (isspace((unsigned char)*f))
        f++;
      while (isspace((unsigned char)*s))
        s++;
      continue;
    }
    if (*f != '%') {
      if (*s != *f)
        break;
      s++;
      f++;
      continue;
    }
    f++;
    if (*f == 'd' || *f == 'i' || *f == 'u' || *f == 'x') {
      int base = (*f == 'x') ? 16 : ((*f == 'i') ? 0 : 10);
      char *end = NULL;
      long val = strtol(s, &end, base);
      if (end == s)
        break;
      int *out = va_arg(ap, int *);
      *out = (int)val;
      s = end;
      count++;
      f++;
    } else if (*f == 's') {
      while (isspace((unsigned char)*s))
        s++;
      char *out = va_arg(ap, char *);
      int k = 0;
      while (*s && !isspace((unsigned char)*s)) {
        out[k++] = *s++;
      }
      out[k] = 0;
      if (k == 0)
        break;
      count++;
      f++;
    } else if (*f == 'c') {
      char *out = va_arg(ap, char *);
      *out = *s++;
      count++;
      f++;
    } else {
      break;
    }
  }
  va_end(ap);
  return count;
}
