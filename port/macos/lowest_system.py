"""port/macos/lowest_system.py: the oldest macOS the port's own Mac programs are built for.

Printed when run (port/macos/libraries.sh). macOS 15 is the first whose Metal knows math_mode, by which the shaders'
sums are done as written (host/metal_source.c). An application needs a later one if a library in it does:
bundle.py says which."""

# build_host.py imports this target for the loader. bundle.py takes the highest minimum among the loader and libraries.
LOWEST_SYSTEM = "15.0"

if __name__ == "__main__":
    print(LOWEST_SYSTEM)
