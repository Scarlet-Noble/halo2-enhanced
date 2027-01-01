#!/usr/bin/env python3
"""port/macos/graphics/build.py: compiles port/graphics and port/window
natively for arm64 macOS and runs those of the port's own tests that can run
there. No game data. No window on a screen, no sound; one test at a time.
Output under build/port/macos-gfx/ (summary.txt). A failed test does not change the script's exit status.

    python3 port/macos/graphics/build.py

Start at main for the two builds and the Vulkan probe. The "plain" build
uses the port's C as it is. It runs the host C tests and checks which
game-style C++ tests build. The probe then tries MoltenVK and writes its
output to out/vk_probe.txt if the probe compiles.

The translated function rebuilds the game-style tests and runs them under
"lp64+bias". This lets tests use video memory at game addresses below 4 GB.
It uses a copy of port/platform with native pointers in place of the game's
4-byte addresses. This differs from the shipping layout. The compiler applies
port/macos/pass/host_bias.cpp to the device and the tests.
"""
import concurrent.futures
import os
import pathlib
import re
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[3]
sys.path.append(str(ROOT / "tools"))
import source_tree  # noqa: E402  (where a file of the game lies)
HERE = pathlib.Path("port/macos/graphics")
OUT = ROOT / "build" / "port" / "macos-gfx"
LLVM = "/opt/homebrew/opt/llvm@22/bin/"
SDK = subprocess.check_output(["xcrun", "--show-sdk-path"], text=True).strip()
TARGET = ["--target=arm64-apple-macos14", "-isysroot", SDK]
# The plain build skips the compiler pass. Both builds use mac_compat.h and the test runtime.
CC = [LLVM + "clang"] + TARGET + [
    "-std=c99", "-O1", "-g", "-ffp-contract=off", "-Iport/compat/not_x86", "-Iport/platform",
    "-include", "port/compat/not_x86/x86_names.h", "-include", str(HERE / "mac_compat.h"),
    "-Wall", "-Wextra", "-Wno-unused-parameter", "-Wno-ignored-attributes"]
CXX = [LLVM + "clang++"] + TARGET + [
    "-std=gnu++11", "-fms-extensions", "-fno-exceptions", "-fno-rtti", "-fno-threadsafe-statics", "-fshort-wchar",
    "-fno-builtin", "-ffp-contract=off", "-DGAME_BUILD=1", "-O1", "-g", "-w",
    "-Iport/platform", "-Iport/graphics", "-Iport/compat/not_x86"]
JOBS = 3
CHECKED = ("pixel_test", "water_test", "merge_test", "draw_test", "frame_test", "combine_test", "division_test",
           "spread_test", "depth_test", "stipple_test", "outside_test", "twosided_test", "gamma_test", "frames_test",
           "faults_test")
HOST_TESTS = ["program", "wide", "stream", "limits", "shapes", "decode", "fraction", "code"]


def run(cmd, **more):
    return subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True, errors="replace", **more)


def compile_all(jobs):
    """Compile the sources in parallel and return a map from source names to object paths.
    Each job gives the command, source and object path. A failed compile gives None for that source.
    Each log goes beside its object."""
    def compile_source(job):
        cmd, src, obj = job
        result = run(cmd + ["-c", str(src), "-o", str(obj)])
        obj.with_suffix(".log").write_text(result.stderr)
        return str(src), obj if result.returncode == 0 else None
    with concurrent.futures.ThreadPoolExecutor(JOBS) as pool:
        return dict(pool.map(compile_source, jobs))


def error_excerpt(obj):
    """Return up to six compiler or linker errors with repository-relative paths."""
    text = obj.with_suffix(".log").read_text()
    # A linker error can take several of the six lines.
    lines = [line for line in text.splitlines() if "error:" in line or "Undefined" in line or '", referenced' in line]
    return "\n      ".join(line.replace(str(ROOT) + "/", "") for line in lines[:6])


def environment():
    # Drop inherited HALO2_PORT_ settings before applying the test settings.
    env = {k: v for k, v in os.environ.items() if not k.startswith("HALO2_PORT_")}
    env.update(HALO2_PORT_SHAPES="0", HALO2_PORT_DRIVER_CODE="0",
               SHAPES_TEST_FILE=str(OUT / "out" / "shapes-host.bin"), CODE_TEST_FOLDER=str(OUT / "out" / "code-host"))
    # Ask SDL 2 and SDL 3 for dummy video and audio drivers.
    env.update(SDL_VIDEODRIVER="dummy", SDL_VIDEO_DRIVER="dummy", SDL_AUDIODRIVER="dummy", SDL_AUDIO_DRIVER="dummy")
    return env


def run_test(say, name, exe, words=(), **more):
    """one program, alone; its output under out/"""
    try:
        result = run([str(exe)] + list(words), timeout=240, env=dict(environment(), **more))
        text, status = result.stdout + result.stderr, result.returncode
    except subprocess.TimeoutExpired as e:  # (run() has killed it)
        # A timeout can leave only partial output, and stdout may be None.
        text, status = str(e.stdout), "timeout"
    (OUT / "out" / (name + ".out")).write_text(text)
    # Require a done line even on a zero exit so an early exit can fail the test.
    lines = text.splitlines()
    passed = sum(line.startswith("PASS ") for line in lines)
    failed = [line for line in lines if line.startswith("FAIL ")]
    done = any(line.startswith("done ") for line in lines)
    verdict = "OK  " if status == 0 and done and not failed else "FAIL"
    say.append("%s %s: exit %s, %d PASS, %d FAIL%s" % (verdict, name, status, passed, len(failed),
                                                    "" if done else ", not finished"))
    # Keep the comparison counts and a few clues to a failure in the summary.
    if "check" in name:
        say.extend("      " + line[:220] for line in lines if line.startswith("frames checked "))
    if verdict == "FAIL":
        say.extend("      " + line[:220] for line in
                   (failed[:3] + [line for line in lines if "graphics:" in line][:3] or lines[-3:]))


def device_sources():
    sources = sorted((ROOT / "port" / "graphics").glob("*.c"))
    sources += [s for s in sorted((ROOT / "port" / "window").glob("*.c"))
                if "_test" not in s.name and not s.name.startswith("window_system")]
    sources += [ROOT / "port" / "runtime" / "errors.c"]
    return [s.relative_to(ROOT) for s in sources]


def game_test_sources():
    """List the game-style C++ tests in build order, relative to the repository root."""
    return [s.relative_to(ROOT) for s in sorted((ROOT / "port/graphics").glob("*_test.cpp"))]


def build_device(say, where, cc, base):
    """the device and window as one archive; None when a file does not compile"""
    (where / "obj").mkdir(parents=True, exist_ok=True)
    jobs = [(cc, s, where / "obj" / (s.stem + ".o")) for s in device_sources()]
    # runtime_mac.c applies the base itself when it maps video memory.
    plain = [c for c in cc if not c.startswith("-fpass-plugin")]
    jobs.append((plain + ["-DPORT_MACOS_BASE=%s" % base], HERE / "runtime_mac.c", where / "obj" / "runtime_mac.o"))
    built = compile_all(jobs)
    say.append("device, window, runtime: %d of %d files compile" % (sum(1 for o in built.values() if o), len(built)))
    for (_, src, obj) in jobs:
        if not built[str(src)]:
            say.append("  FAIL %s\n      %s" % (src, error_excerpt(obj)))
    if None in built.values():
        return None
    library = where / "obj" / "device.a"
    run([LLVM + "llvm-ar", "rcs", str(library)] + [str(o) for o in built.values()])
    return library


def defined(path):
    out = run([LLVM + "llvm-nm", "-g", "--defined-only", "-P", str(path)]).stdout
    return [fields[0] for fields in (line.split() for line in out.splitlines())
            if len(fields) > 1 and fields[1] in "TDSBC"]


def build_tests(say, where, tests, library, link_more=()):
    """Compile and link each test and return the successful (source, program) pairs.
    Each test gives a compiler command and a source path. Append failures to say."""
    (where / "test").mkdir(parents=True, exist_ok=True)
    jobs = [(cc, src, where / "test" / (src.stem + ".o")) for cc, src in tests]
    built = compile_all(jobs)
    # Link in source order so parallel compiles cannot reorder the summary.
    programs = []
    for (_, src, obj) in jobs:
        if not built[str(src)]:
            say.append("NOT COMPILED %s\n      %s" % (src, error_excerpt(obj)))
            continue
        exe = where / "test" / src.stem
        # -force_load brings in the whole archive, including startup code the test never calls by name.
        result = run([LLVM + "clang++"] + TARGET + [str(obj), "-Wl,-force_load," + str(library)] + list(link_more) +
                     ["-o", str(exe)])
        if result.returncode:
            obj.with_suffix(".log").write_text(result.stderr)
            say.append("NOT LINKED %s\n      %s" % (src, error_excerpt(obj)))
            continue
        programs.append((src, exe))
    return programs


def write_game_program():
    """Write the game's built-in vertex program to OUT/game_program.h.
    Read the source's name and the array's from GAME_PROGRAM in port/graphics/test.py."""
    text = (ROOT / "port" / "graphics" / "test.py").read_text()
    file, name = re.search(r'^GAME_PROGRAM = \("([^"]+)", "(\w+)"\)', text, re.M).groups()
    source = (ROOT / source_tree.path_of(file)).read_text(errors="replace")
    array = re.search(r"\b%s\[(\d+)\]\s*=\s*\{([^}]*)\}" % name, source)
    words = re.findall(r"0x[0-9a-fA-F]+", array.group(2))
    (OUT / "game_program.h").write_text("static DWORD const game_program[%s] = {\n%s\n};\n" % (array.group(1), ", ".join(words)))


TABLE = "struct { long stream, offset, format;"


def narrowed(src, where):
    """a test that declares the game's vertex attribute table with long (8 bytes here, 4 in the game): a copy with int"""
    text = (ROOT / src).read_text()
    if TABLE not in text:
        return src
    copy = where / "src" / src.name
    copy.parent.mkdir(exist_ok=True)
    copy.write_text(text.replace(TABLE, "struct { int stream, offset, format;"))
    return copy


def settings_of(name, mode, where):
    """the settings for these Mac runs beside the backend's switches: [(label, words, environment)]"""
    env = {}
    if name == "merge_test":
        env = {"HALO2_PORT_RASTER_THREADS": "4", "HALO2_PORT_VULKAN_TEXTURE_ROOM": "256"}
    elif name == "behind_test":
        env = {"HALO2_PORT_RASTER_THREADS": "1", "HALO2_PORT_FRAME_FILE": str(where / "behind.bmp"),
               "HALO2_PORT_FRAME_FILE_SECONDS": "0"}
    elif name == "frames_test":
        env = {"HALO2_PORT_RASTER_THREADS": "4"}
    if name == "faults_test":
        # Each part runs on its own. The comparison uses the Vulkan list too.
        text = (ROOT / "port" / "graphics" / "test.py").read_text()
        block = re.search(r"^FAULTS_PARTS = (\{.*?\})", text, re.M | re.S).group(1)
        parts = re.findall(r'"(\w+)"', re.search(r'"%s": \[(.*?)\]' % ("headless" if mode == "software" else "vulkan"),
                                                block, re.S).group(1))
        return [(" " + part, [part], {"HALO2_PORT_RASTER_THREADS": "8"}) for part in parts]
    return [("", ["levels", "2"] if name == "levels_test" else [], env)]


def prepare_headers(where):
    """Copy platform headers for native pointers and return the test include folders in trial order."""
    # Bypass the ARM64 branch so PORT_ADDRESS keeps a native pointer in shared records.
    (where / "platform").mkdir(parents=True, exist_ok=True)
    for header in (ROOT / "port" / "platform").glob("*.h"):
        text = header.read_text()
        if header.name == "game_address.h":
            text = text.replace("#if defined(__aarch64__)", "#if 0 /* port/macos/graphics/build.py: native pointers */")
        (where / "platform" / header.name).write_text(text)
    # Some tests declare library calls with 32-bit sizes. Try four headers to avoid conflicting declarations.
    base = ('#pragma once\nextern "C" void *memcpy(void *to, const void *from, __SIZE_TYPE__ size);\n'
            'extern "C" void free(void *block);\n')
    memcmp = 'extern "C" int memcmp(const void *a, const void *b, __SIZE_TYPE__ size);\n'
    memset = 'extern "C" void *memset(void *to, int byte, __SIZE_TYPE__ size);\n'
    variants = (("base", ""), ("with_memcmp", memcmp), ("with_both", memcmp + memset), ("with_memset", memset))
    folders = []
    # Each folder also hides the system stdlib.h so its declarations cannot conflict with test.h.
    for name, declarations in variants:
        folder = where / name
        folder.mkdir(exist_ok=True)
        (folder / "string.h").write_text(base + declarations)
        (folder / "stdlib.h").write_text("#pragma once\n")
        folders.append(folder)
    return folders


def build_pass(say, where):
    """Build the address translation pass and return its compiler flag and window base on success."""
    source = ROOT / "port/macos/pass"
    plugin = where / "host_bias.dylib"
    flags = run([LLVM + "llvm-config", "--cxxflags"]).stdout.split()
    result = run([LLVM + "clang++"] + flags + ["-shared", "-fPIC", "-undefined", "dynamic_lookup",
                                               str(source / "host_bias.cpp"), "-o", str(plugin)])
    if result.returncode:
        say.append("the pass did not build: " + result.stderr[-1000:])
        return
    base = re.search(r"GUEST_BIAS (0x[0-9a-fA-F]+ULL)", (source / "guest_bias.h").read_text()).group(1)
    return "-fpass-plugin=" + str(plugin), base


def write_aliases(where, library):
    """Give the device's exported functions the names the Mac linker expects from the tests."""
    # Add the Mac C prefix to matching function and data names that lack it.
    device = defined(library)
    aliases = ["%s _%s" % (n, n) for n in device if re.match(r"(Direct3D|D3D|XG)\w*$", n)]
    # C++ encodes scopes and types differently. Pair each Mac name with the game's spelling.
    cxx_names = {"__ZN3D3D18MakeRequestedSpaceEjj": "?MakeRequestedSpace@D3D@@YAPCKKK@Z",
                 "__ZN3D3D7CDevice17m_PushSegmentSizeE": "?m_PushSegmentSize@CDevice@D3D@@2KA",
                 "__ZN3D3D8SetFenceEj": "?SetFence@D3D@@YAKK@Z",
                 "__ZN3D3D15BlockOnResourceEP11D3DResource": "?BlockOnResource@D3D@@YAXPAUD3DResource@@@Z",
                 "__ZN3D3D7CDevice14LazySetStateVBEj": "?LazySetStateVB@CDevice@D3D@@QAAXK@Z",
                 "__ZN3D3D8PixelJar24FindSurfaceWithinTextureEP17D3DPixelContainerjjPPhPjS5_S5_S5_":
                     "?FindSurfaceWithinTexture@PixelJar@D3D@@YAXPAUD3DPixelContainer@@KIPAPAEPAK222@Z"}
    # Write the device name first and its alias second, as the Mac linker expects.
    aliases += ["%s %s" % (old, new) for new, old in cxx_names.items() if old in device]
    (where / "aliases.txt").write_text("\n".join(aliases) + "\n")
    return ["-Wl,-alias_list," + str(where / "aliases.txt")]


def build_translated_tests(say, where, headers, plugin, library, link_more):
    """Try headers in order for each test and report only the first success or the last failure."""
    programs = []
    flags = [c for c in CXX if c != "-Iport/platform"]
    # Only the last trial for each source contributes diagnostics to the summary.
    for source in game_test_sources():
        src = narrowed(source, where)
        for folder in headers:
            cxx = flags + ["-I" + str(folder), "-I" + str(where / "platform"), "-I" + str(OUT), plugin]
            trial = []
            linked = build_tests(trial, where, [(cxx, src)], library, link_more)
            if linked:
                break
        say.extend(trial)
        programs += linked
    say.append("lp64+bias: %d game-style test programs built" % len(programs))
    return programs


def run_test_mode(say, where, program, mode, suffix="", **extra):
    """Run each part of a test with the settings for its graphics mode and any extra overrides."""
    src, exe = program
    for label, words, env in settings_of(src.stem, mode, where):
        if mode != "software":
            env["HALO2_PORT_GRAPHICS"] = "vulkan"
        if mode == "vulkan-check":
            env["HALO2_PORT_GRAPHICS_CHECK"] = "1"
        env.update(extra)
        run_test(say, "%s%s (%s%s)" % (src.stem, label, mode, suffix), exe, words, **env)


def run_translated_tests(say, where, programs):
    """Run the software and Vulkan tests, then repeat four comparisons with fast math disabled."""
    # Only linked tests reach these loops. CHECKED adds a comparison for each Vulkan part.
    for program in programs:
        run_test_mode(say, where, program, "software")
        run_test_mode(say, where, program, "vulkan")
        if program[0].stem in CHECKED:
            run_test_mode(say, where, program, "vulkan-check")

    # Request another comparison without fast math for each of the four that linked.
    say.append("== vulkan-check again with MVK_CONFIG_FAST_MATH_ENABLED=0")
    for program in programs:
        if program[0].stem in ("pixel_test", "merge_test", "water_test", "draw_test"):
            run_test_mode(say, where, program, "vulkan-check", ", no fast math", MVK_CONFIG_FAST_MATH_ENABLED="0")


def translated(say):
    """Build and run the game-style graphics tests with native pointers and translated game addresses."""
    # Keep the native pointer headers and objects apart from the plain build.
    where = OUT / "bias"
    headers = prepare_headers(where)
    built = build_pass(say, where)
    if built is None:
        return
    plugin, base = built
    # The device and the tests must agree on pointer sizes and where game addresses lead.
    cc = [c if c != "-Iport/platform" else "-I" + str(where / "platform") for c in CC] + [plugin]
    library = build_device(say, where, cc, base)
    if library is None:
        return
    # Supply game_program.h for tests such as draw_test.cpp and aliases for the linker.
    write_game_program()
    link_more = write_aliases(where, library)
    programs = build_translated_tests(say, where, headers, plugin, library, link_more)
    run_translated_tests(say, where, programs)


def main():
    # Start with a clean output folder to keep stale results out of the summary.
    shutil.rmtree(OUT, ignore_errors=True)
    (OUT / "out").mkdir(parents=True)
    # Stop if the plain device fails to compile. Later test failures go in the summary.
    say = ["== plain build"]
    library = build_device(say, OUT, CC, "0ull")
    if library is None:
        return finish(say, 1)
    # Run the host C tests that link.
    tests = [(CC, pathlib.Path("port/graphics/host") / (n + "_test.c")) for n in HOST_TESTS]
    for src, exe in build_tests(say, OUT, tests, library):
        run_test(say, src.stem, exe)
    # Only try to build the C++ tests here. PORT_ADDRESS fields hold four bytes,
    # but PORT_LOAD still applies the Mac base to addresses from 0x10000 up.
    say.append("== plain build, game-style tests")
    sources = game_test_sources()
    linked = build_tests(say, OUT, [(CXX, s) for s in sources], library)
    say.append("%d of %d build" % (len(linked), len(sources)))
    # The probe opens MoltenVK directly. Save its stdout even if it reports no device.
    say.append("== Vulkan probe (out/vk_probe.txt)")
    probe = OUT / "vk_probe"
    result = run([LLVM + "clang"] + TARGET + ["-I/opt/homebrew/include", str(HERE / "vk_probe.c"), "-o", str(probe)])
    if result.returncode == 0:
        result = run([str(probe), "/opt/homebrew/lib/libMoltenVK.dylib"], timeout=60)
        (OUT / "out" / "vk_probe.txt").write_text(result.stdout)
        say.append(result.stdout.rstrip())
    else:
        say.append(result.stderr[-1000:])
    # Rebuild for access to game memory above the low 4 GB reserved by macOS.
    say.append("== lp64+bias build")
    translated(say)
    return finish(say, 0)


def finish(say, status):
    text = "\n".join(say) + "\n"
    (OUT / "summary.txt").write_text(text)
    print(text)
    return status


if __name__ == "__main__":
    raise SystemExit(main())
