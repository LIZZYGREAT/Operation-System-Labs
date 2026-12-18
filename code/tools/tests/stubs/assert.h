#ifndef __HOST_STUB_ASSERT_H__
#define __HOST_STUB_ASSERT_H__

int printf(const char *, ...);
void exit(int);

#define assert(expr)                                                       \
    do                                                                     \
    {                                                                      \
        if (!(expr))                                                       \
        {                                                                  \
            printf("ASSERT FAILED: %s:%d: %s\n", __FILE__, __LINE__, #expr); \
            exit(1);                                                       \
        }                                                                  \
    } while (0)

#endif /* !__HOST_STUB_ASSERT_H__ */
