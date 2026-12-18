/* Minimal freestanding type + libc declarations for AetherRT.
 * Purpose: aetrt.c / agp_rt.c must compile with ONLY a bare C compiler (TinyCC -> gcc),
 * without any system headers, because the ISO ships tcc but no libc6-dev.
 * All symbols resolve against glibc at link/runtime (x86_64 LP64). */
#ifndef AETRT_LIBC_H
#define AETRT_LIBC_H

typedef unsigned long rt_size_t;
typedef long rt_ssize_t;
typedef long intptr_t;
typedef unsigned long uintptr_t;
typedef unsigned int uint32_t;
typedef int int32_t;
typedef unsigned short uint16_t;
typedef long int64_t;
typedef unsigned long uint64_t;

struct rt_timespec { long tv_sec; long tv_nsec; };
typedef struct _IO_FILE FILE;
extern FILE *stdin;
extern FILE *stdout;
extern FILE *stderr;

extern void *malloc(rt_size_t);
extern void free(void *);
extern void exit(int);
extern void _exit(int);
extern int printf(const char *, ...);
extern int fprintf(FILE *, const char *, ...);
extern int snprintf(char *, rt_size_t, const char *, ...);
extern int fflush(FILE *);
extern FILE *fopen(const char *, const char *);
extern int fclose(FILE *);
extern rt_size_t fread(void *, rt_size_t, rt_size_t, FILE *);
extern rt_size_t fwrite(const void *, rt_size_t, rt_size_t, FILE *);
extern int fseek(FILE *, long, int);
extern long ftell(FILE *);
extern char *fgets(char *, int, FILE *);
extern rt_size_t strlen(const char *);
extern int strcmp(const char *, const char *);
extern void *memcpy(void *, const void *, rt_size_t);
extern void *memset(void *, int, rt_size_t);
extern long long strtoll(const char *, char **, int);
extern int usleep(unsigned int);
extern int clock_gettime(int, struct rt_timespec *);
extern int system(const char *);
extern char *getenv(const char *);
extern int rand(void);
extern rt_ssize_t write(int, const void *, rt_size_t);
extern rt_ssize_t read(int, void *, rt_size_t);
extern int close(int);
extern int socket(int, int, int);
extern int connect(int, const void *, unsigned int);
extern int poll(void *, unsigned long, int);
extern int *__errno_location(void);
#define rt_errno (*__errno_location())

#define RT_SEEK_END 2
#define RT_SEEK_SET 0
#define RT_AF_UNIX 1
#define RT_SOCK_STREAM 1
#define RT_POLLIN 1
#define RT_POLLERR 8
#define RT_POLLHUP 16
#define RT_EINTR 4
#define RT_CLOCK_MONOTONIC 1

struct rt_pollfd { int fd; short events; short revents; };
struct rt_sockaddr_un { unsigned short sun_family; char sun_path[108]; };

#endif
