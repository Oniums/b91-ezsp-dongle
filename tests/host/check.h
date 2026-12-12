/* Native regression checks remain enabled with the vendor SDK's release headers. */
#ifndef B91_TEST_CHECK_H
#define B91_TEST_CHECK_H
extern int dprintf(int fd, const char *format, ...);
#define CHECK(condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
        {                                                                                                              \
            dprintf(2, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition);                                   \
            __builtin_abort();                                                                                         \
        }                                                                                                              \
    } while (0)
#endif
