// port/macos/memory.s: the image's memory functions, exit hooks and sqrtf. Start at memcpy, which shares memmove's code.
// The game passes 4-byte addresses and sizes. Writing w2 clears the high half of x2.
// The copies and memset return the original destination in x0, so only the working pointers get GUEST_BIAS.
// They take 32 bytes at a time, then 8 and 1. Each copy reads a whole block before writing it, and runs backward when the
// destination lies inside the source, so overlaps come out right.
// Only registers a call may change are used.
    .text
    .p2align 2

    .globl memcpy
    .globl memmove
    .type memcpy, %function
    .type memmove, %function
memcpy:
memmove:
    mov     w2, w2
    orr     x3, x0, #0x10000000000
    orr     x4, x1, #0x10000000000
    sub     w5, w0, w1
    cmp     w5, w2                      // (destination - source) below the size: copy from the end
    b.lo    5f
    subs    x2, x2, #32
    b.lo    2f
1:  ldp     q0, q1, [x4], #32
    stp     q0, q1, [x3], #32
    subs    x2, x2, #32
    b.hs    1b
// Undo 32 and subtract 8 in one step to test for another whole block.
2:  adds    x2, x2, #24                 // bytes left, less 8
    b.lo    4f
3:  ldr     x5, [x4], #8
    str     x5, [x3], #8
    subs    x2, x2, #8
    b.hs    3b
4:  adds    x2, x2, #8
    b.eq    11f
12: ldrb    w5, [x4], #1
    strb    w5, [x3], #1
    subs    x2, x2, #1
    b.ne    12b
    ret
// The backward loads and stores subtract their size before using the address.
5:  add     x3, x3, x2
    add     x4, x4, x2
    subs    x2, x2, #32
    b.lo    7f
6:  ldp     q0, q1, [x4, #-32]!
    stp     q0, q1, [x3, #-32]!
    subs    x2, x2, #32
    b.hs    6b
7:  adds    x2, x2, #24
    b.lo    9f
8:  ldr     x5, [x4, #-8]!
    str     x5, [x3, #-8]!
    subs    x2, x2, #8
    b.hs    8b
9:  adds    x2, x2, #8
    b.eq    11f
10: ldrb    w5, [x4, #-1]!
    strb    w5, [x3, #-1]!
    subs    x2, x2, #1
    b.ne    10b
11: ret

    .globl memset
    .type memset, %function
// Repeating the low byte fills both the 32-byte and 8-byte blocks with the same value.
memset:
    mov     w2, w2
    orr     x3, x0, #0x10000000000
    dup     v0.16b, w1
    subs    x2, x2, #32
    b.lo    2f
1:  stp     q0, q0, [x3], #32
    subs    x2, x2, #32
    b.hs    1b
2:  adds    x2, x2, #24
    b.lo    4f
3:  str     d0, [x3], #8
    subs    x2, x2, #8
    b.hs    3b
4:  adds    x2, x2, #8
    b.eq    6f
5:  strb    w1, [x3], #1
    subs    x2, x2, #1
    b.ne    5b
6:  ret

    .globl memcmp
    .type memcmp, %function
// Compare eight bytes at a time, then single bytes. Return the first unequal byte pair's difference or zero.
memcmp:
    mov     w2, w2
    orr     x3, x0, #0x10000000000
    orr     x4, x1, #0x10000000000
    mov     w0, #0
    subs    x2, x2, #8
    b.lo    2f
1:  ldr     x5, [x3], #8
    ldr     x6, [x4], #8
    cmp     x5, x6
    b.ne    5f
    subs    x2, x2, #8
    b.hs    1b
2:  adds    x2, x2, #8
    b.eq    4f
3:  ldrb    w5, [x3], #1
    ldrb    w6, [x4], #1
    subs    w0, w5, w6
    b.ne    4f
    subs    x2, x2, #1
    b.ne    3b
4:  ret
// Reverse the words so counting leading zeros in their XOR starts at the lowest address.
5:  rev     x5, x5                      // the first differing byte of the eight
    rev     x6, x6
    eor     x7, x5, x6
    clz     x7, x7
    and     x7, x7, #~7
    lsl     x5, x5, x7
    lsl     x6, x6, x7
    lsr     x5, x5, #56
    lsr     x6, x6, #56
    sub     w0, w5, w6
    ret

// The image's on_exit and atexit report success without saving a callback.
    .globl on_exit
    .globl atexit
    .type on_exit, %function
    .type atexit, %function
on_exit:
atexit:
    mov     w0, #0
    ret

// float sqrtf(float) gives the square root of s0 in s0. The math list in build_host.py includes sqrt but omits sqrtf.
    .globl sqrtf
    .type sqrtf, %function
sqrtf:
    fsqrt   s0, s0
    ret
