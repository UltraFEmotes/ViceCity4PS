/* Relative paths on the PS4 (ps4/README.md): the console's file calls fail on a relative path (EINVAL - Ship of
 * Harkinian's PS4 port found it), while reVC, like the PC game, chdir()s into its folders and opens "models/gta3.img".
 * The executable is linked with --wrap for each call below (ps4/CMakeLists.txt), so every caller - the game, mpg123,
 * OpenAL - goes through here: a relative path is made absolute against a current directory kept here, which chdir()
 * and getcwd() set and read instead of the kernel's. Backslashes become slashes; "." and ".." are folded. */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define PS4_PATH_MAX 1024

static char cwd[PS4_PATH_MAX] = "/data/GTAVC";
static pthread_mutex_t cwdLock = PTHREAD_MUTEX_INITIALIZER;

/* `in` made absolute and folded into `out` (PS4_PATH_MAX bytes) */
static const char *
resolve(const char *in, char *out)
{
	char joined[PS4_PATH_MAX * 2];
	if(in == NULL)
		return NULL;
	if(in[0] == '/' || in[0] == '\\')
		snprintf(joined, sizeof(joined), "%s", in);
	else{
		pthread_mutex_lock(&cwdLock);
		snprintf(joined, sizeof(joined), "%s/%s", cwd, in);
		pthread_mutex_unlock(&cwdLock);
	}
	/* fold: components into out, "." dropped, ".." removes the last one */
	size_t len = 0;
	const char *p = joined;
	out[0] = '\0';
	while(*p){
		while(*p == '/' || *p == '\\')
			p++;
		const char *start = p;
		while(*p && *p != '/' && *p != '\\')
			p++;
		size_t n = (size_t)(p - start);
		if(n == 0 || (n == 1 && start[0] == '.'))
			continue;
		if(n == 2 && start[0] == '.' && start[1] == '.'){
			while(len > 0 && out[len - 1] != '/')
				len--;
			if(len > 0)
				len--;
			out[len] = '\0';
			continue;
		}
		if(len + 1 + n >= PS4_PATH_MAX){
			errno = ENAMETOOLONG;
			return NULL;
		}
		out[len++] = '/';
		memcpy(out + len, start, n);
		len += n;
		out[len] = '\0';
	}
	if(len == 0)
		strcpy(out, "/");
	return out;
}

FILE *__real_fopen(const char *path, const char *mode);
FILE *__real_freopen(const char *path, const char *mode, FILE *stream);
int __real_open(const char *path, int flags, ...);
int __real_stat(const char *path, struct stat *st);
int __real_lstat(const char *path, struct stat *st);
int __real_access(const char *path, int mode);
DIR *__real_opendir(const char *path);
int __real_mkdir(const char *path, mode_t mode);
int __real_remove(const char *path);
int __real_rename(const char *from, const char *to);
int __real_unlink(const char *path);
int __real_rmdir(const char *path);

FILE *
__wrap_fopen(const char *path, const char *mode)
{
	char buf[PS4_PATH_MAX];
	return __real_fopen(resolve(path, buf), mode);
}

FILE *
__wrap_freopen(const char *path, const char *mode, FILE *stream)
{
	char buf[PS4_PATH_MAX];
	return __real_freopen(path ? resolve(path, buf) : NULL, mode, stream);
}

int
__wrap_open(const char *path, int flags, ...)
{
	char buf[PS4_PATH_MAX];
	int mode = 0;
	if(flags & O_CREAT){
		va_list ap;
		va_start(ap, flags);
		mode = va_arg(ap, int);
		va_end(ap);
	}
	return __real_open(resolve(path, buf), flags, mode);
}

int __wrap_stat(const char *path, struct stat *st) { char buf[PS4_PATH_MAX]; return __real_stat(resolve(path, buf), st); }
int __wrap_lstat(const char *path, struct stat *st) { char buf[PS4_PATH_MAX]; return __real_lstat(resolve(path, buf), st); }
int __wrap_access(const char *path, int mode) { char buf[PS4_PATH_MAX]; return __real_access(resolve(path, buf), mode); }
DIR *__wrap_opendir(const char *path) { char buf[PS4_PATH_MAX]; return __real_opendir(resolve(path, buf)); }
int __wrap_mkdir(const char *path, mode_t mode) { char buf[PS4_PATH_MAX]; return __real_mkdir(resolve(path, buf), mode); }
int __wrap_remove(const char *path) { char buf[PS4_PATH_MAX]; return __real_remove(resolve(path, buf)); }
int __wrap_unlink(const char *path) { char buf[PS4_PATH_MAX]; return __real_unlink(resolve(path, buf)); }
int __wrap_rmdir(const char *path) { char buf[PS4_PATH_MAX]; return __real_rmdir(resolve(path, buf)); }

int
__wrap_rename(const char *from, const char *to)
{
	char a[PS4_PATH_MAX], b[PS4_PATH_MAX];
	return __real_rename(resolve(from, a), resolve(to, b));
}

int
__wrap_chdir(const char *path)
{
	char buf[PS4_PATH_MAX];
	struct stat st;
	const char *abs = resolve(path, buf);
	if(abs == NULL || __real_stat(abs, &st) != 0)
		return -1;
	if(!S_ISDIR(st.st_mode)){
		errno = ENOTDIR;
		return -1;
	}
	pthread_mutex_lock(&cwdLock);
	snprintf(cwd, sizeof(cwd), "%s", abs);
	pthread_mutex_unlock(&cwdLock);
	return 0;
}

char *
__wrap_getcwd(char *buf, size_t size)
{
	pthread_mutex_lock(&cwdLock);
	size_t n = strlen(cwd);
	if(buf == NULL || size <= n){
		pthread_mutex_unlock(&cwdLock);
		errno = buf == NULL ? EINVAL : ERANGE;
		return NULL;
	}
	memcpy(buf, cwd, n + 1);
	pthread_mutex_unlock(&cwdLock);
	return buf;
}
