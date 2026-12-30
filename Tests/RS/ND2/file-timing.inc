/* Appended only to the disposable port/np2a_dosio.c.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#if defined(NP2A_RS)
#include <pthread.h>

static void *file_other_thread(void *failure)
{
    return rs_file_times ? failure : NULL;
}

__attribute__((visibility("default"))) int rs_file_clock_check(void)
{
    if (rs_file_times) return 0;
    FILEH f = tmpfile();
    if (!f) return 0;
    RSFileTimes elapsed = {0};
    rs_file_times = &elapsed;
    unsigned ok = 1;
    pthread_t worker;
    void *inherited = NULL;
    if (pthread_create(&worker, NULL, file_other_thread, f) ||
        pthread_join(worker, &inherited) || inherited) ok = 0;
    for (unsigned i=0; i<128 && ok; ++i) {
        unsigned out = ~i;
        ok = file_seek(f, 17, FSEEK_SET) == 17 &&
             file_write(f, &i, sizeof i) == sizeof i &&
             file_seek(f, 17, FSEEK_SET) == 17 &&
             file_read(f, &out, sizeof out) == sizeof out && out == i;
    }
    if (!elapsed.read || !elapsed.write || !elapsed.seek) ok = 0;
    errno = 0;
    if (file_seek(f, -1, FSEEK_SET) != -1 || errno != EINVAL) ok = 0;
    rs_file_times = NULL;
    RSFileTimes before = elapsed;
    unsigned value;
    if (file_seek(f, 17, FSEEK_SET) != 17 ||
        file_read(f, &value, sizeof value) != sizeof value || value != 127 ||
        elapsed.read != before.read || elapsed.write != before.write ||
        elapsed.seek != before.seek) ok = 0;
    file_close(f);
    return ok;
}
#endif
