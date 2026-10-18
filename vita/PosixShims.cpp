// TH08 Vita build: POSIX functions the compatibility layer references
// but the Vita newlib does not implement.  None of them is on a game-state path.
#include <errno.h>
#include <glob.h>
#include <sys/types.h>
#include <stddef.h>

extern "C" ssize_t readlink(const char *, char *, size_t)
{
    errno = ENOENT;
    return -1;
}

extern "C" int glob(const char *, int, int (*)(const char *, int), glob_t *result)
{
    if (result != NULL)
    {
        result->gl_pathc = 0;
        result->gl_pathv = NULL;
    }
    return -3; // GLOB_NOMATCH (not defined by the Vita newlib glob.h)
}

extern "C" void globfree(glob_t *) {}
