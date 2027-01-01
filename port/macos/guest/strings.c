/* port/macos/guest/strings.c supplies the game's C string functions inside the game image.
   As for the game itself, the compiler pass in pass/guest_bias.cpp adds the base of the Mac's memory window
   when these functions read or write memory. Start at fold for the comparisons that ignore case.
   Only ASCII letters have two cases. As in port/compat/runtime/text.h, counted comparisons stop at the limit. */
typedef unsigned int size_t;
/* Use two bytes for the game's wide characters because the Mac's wchar_t takes four. */
typedef unsigned short wide;

static int fold(int c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; }

size_t strlen(const char *s)
{
    const char *p = s;
    while (*p)
        ++p;
    return p - s;
}
char *strcpy(char *to, const char *from)
{
    char *p = to;
    while ((*p++ = *from++))
        ;
    return to;
}
/* Both strncpy and port_wcsncpy pad short copies with zeros. A full copy has no room for one. */
char *strncpy(char *to, const char *from, size_t n)
{
    size_t i = 0;
    for (; i < n && from[i]; ++i)
        to[i] = from[i];
    for (; i < n; ++i)
        to[i] = 0;
    return to;
}
int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b)
        ++a, ++b;
    return (unsigned char)*a - (unsigned char)*b;
}
int strncmp(const char *a, const char *b, size_t n)
{
    for (; n; ++a, ++b, --n)
        if (!*a || *a != *b)
            return (unsigned char)*a - (unsigned char)*b;
    return 0;
}
int _strnicmp(const char *a, const char *b, size_t n)
{
    for (; n; ++a, ++b, --n) {
        int left = fold((unsigned char)*a), right = fold((unsigned char)*b);
        if (!left || left != right)
            return left - right;
    }
    return 0;
}
char *strchr(const char *s, int c)
{
    for (;; ++s) {
        if (*s == (char)c)
            return (char *)s;
        if (!*s)
            return 0;
    }
}
char *strrchr(const char *s, int c)
{
    const char *last = 0;
    for (;; ++s) {
        if (*s == (char)c)
            last = s;
        if (!*s)
            return (char *)last;
    }
}
char *strstr(const char *s, const char *part)
{
    if (!*part)
        return (char *)s;
    for (; *s; ++s) {
        size_t i = 0;
        while (part[i] && s[i] == part[i])
            ++i;
        if (!part[i])
            return (char *)s;
    }
    return 0;
}
size_t strspn(const char *s, const char *set)
{
    size_t n = 0;
    while (s[n] && strchr(set, s[n]))
        ++n;
    return n;
}
char *strpbrk(const char *s, const char *set)
{
    for (; *s; ++s)
        if (strchr(set, *s))
            return (char *)s;
    return 0;
}

size_t wcslen(const wide *s)
{
    const wide *p = s;
    while (*p)
        ++p;
    return p - s;
}
/* PORT_WIDE in port/compat/port_crt.h gives wcslen and the next two comparisons a port_ prefix on ELF. */
size_t port_wcslen(const wide *s) { return wcslen(s); }
int port_wcscmp(const wide *a, const wide *b)
{
    while (*a && *a == *b)
        ++a, ++b;
    return *a - *b;
}
int port_wcsncmp(const wide *a, const wide *b, size_t n)
{
    for (; n; ++a, ++b, --n)
        if (!*a || *a != *b)
            return *a - *b;
    return 0;
}
int _wcsicmp(const wide *a, const wide *b)
{
    while (*a && fold(*a) == fold(*b))
        ++a, ++b;
    return fold(*a) - fold(*b);
}
wide *port_wcschr(const wide *s, wide c)
{
    for (;; ++s) {
        if (*s == c)
            return (wide *)s;
        if (!*s)
            return 0;
    }
}
wide *port_wcsncpy(wide *to, const wide *from, size_t n)
{
    size_t i = 0;
    for (; i < n && from[i]; ++i)
        to[i] = from[i];
    for (; i < n; ++i)
        to[i] = 0;
    return to;
}
/* Here n limits the appended text. The final zero needs one more place. */
wide *port_wcsncat(wide *to, const wide *from, size_t n)
{
    wide *p = to + wcslen(to);
    for (; n && *from; --n)
        *p++ = *from++;
    *p = 0;
    return to;
}
