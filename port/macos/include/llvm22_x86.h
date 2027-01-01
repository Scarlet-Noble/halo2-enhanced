/* port/macos/include/llvm22_x86.h supplies sqrtss when clang lacks it. Only the first float changes.
   link_pc.sh includes this header in the x86 game compile command for the lists that link_game.py reads. */
#ifndef PORT_MACOS_LLVM22_X86_H
#define PORT_MACOS_LLVM22_X86_H
#if !__has_builtin(__builtin_ia32_sqrtss)
#define __builtin_ia32_sqrtss(a) __extension__({ __typeof__(a) port_root_ = (a); \
    port_root_[0] = __builtin_sqrtf(port_root_[0]); port_root_; })
#endif
#endif
