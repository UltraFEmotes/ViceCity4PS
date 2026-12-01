#!/usr/bin/env python3
"""reVC for the PS4 (ps4/README.md): dependencies, the game, the .pkg - Python 3, standard library only.

    python3 ps4/build.py                 everything that's missing or changed: deps, reVC, the package
    python3 ps4/build.py deps            only OpenAL Soft and mpg123 (built for the PS4 into ps4/deps/sysroot)
    python3 ps4/build.py --clean         every build folder from scratch
    options: --toolchain DIR (else OO_PS4_TOOLCHAIN), --icon IMAGE, --background IMAGE (remembered in ps4/build)

The package lands in ps4/build/pkg. The console needs the PC game's files in /data/GTAVC and Piglet's shader compiler
pair in /data/self/system/common/lib (ps4/README.md).
"""
import argparse
import hashlib
import os
import shutil
import struct
import subprocess
import sys
import tarfile
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
BUILD = os.path.join(HERE, "build")
DEPS = os.path.join(HERE, "deps")
SYSROOT = os.path.join(DEPS, "sysroot")
TOOLCHAIN_FILE = os.path.join(HERE, "ps4-openorbis.cmake")

# pinned sources (url, sha256, folder inside the archive)
SOURCES = {
    "mpg123": ("https://www.mpg123.de/download/mpg123-1.32.10.tar.bz2",
               "87b2c17fe0c979d3ef38eeceff6362b35b28ac8589fbf1854b5be75c9ab6557c", "mpg123-1.32.10"),
    "openal": ("https://github.com/kcat/openal-soft/archive/refs/tags/1.23.1.tar.gz",
               "dfddf3a1f61059853c625b7bb03de8433b455f2f79f89548cbcbd5edca3d4a4a", "openal-soft-1.23.1"),
    # the installer (src/skel/sdl2/ps4_install.cpp): InstallShield cabinets on the PC disc 1
    "zlib": ("https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz",
             "9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23", "zlib-1.3.1"),
    "unshield": ("https://github.com/twogood/unshield/archive/refs/tags/1.6.2.tar.gz",
                 "a937ef596ad94d16e7ed2c8553ad7be305798dcdcfd65ae60210b1e54ab51a2f", "unshield-1.6.2"),
}

TITLE = "Grand Theft Auto: Vice City"
TITLE_ID = "REVC00001"
CONTENT_ID = "IV0000-REVC00001_00-REVCPS4000000000"
# what Piglet needs from the application (Ship of Harkinian's PS4 port, package.sh): this program auth id and auth info
PAID = "0x3800000000000035"
AUTHINFO = ("000000000000000000000000001C004000FF000000000080000000000000000000000000000000000000008000400040000000000000"
            "008000000000000000080040FFFF000000F00000000000000000000000000000000000000000000000000000000000000000000000"
            "0000000000000000000000000000000000000000000000000000000000")  # 136 bytes, as OpenOrbis's Piglet sample


def log(message):
    print("[ps4] " + message, flush=True)


def fail(message):
    sys.exit("error: " + message)


def run(cmd, cwd=None, env=None):
    log(" ".join(cmd) if len(" ".join(cmd)) < 300 else cmd[0] + " ...")
    if subprocess.run(cmd, cwd=cwd, env=env).returncode:
        fail("%s failed" % os.path.basename(cmd[0]))


def toolchain(arg):
    note = os.path.join(BUILD, "toolchain.txt")
    remembered = open(note).read().strip() if os.path.isfile(note) else None
    for candidate in (arg, os.environ.get("OO_PS4_TOOLCHAIN"), remembered):
        if candidate and os.path.isfile(os.path.join(candidate, "link.x")):
            os.makedirs(BUILD, exist_ok=True)
            with open(note, "w") as f:
                f.write(os.path.abspath(candidate) + "\n")
            return os.path.abspath(candidate)
    fail("no OpenOrbis toolchain: --toolchain <PS4Toolchain folder> or OO_PS4_TOOLCHAIN")


def fetch(name):
    url, sha, folder = SOURCES[name]
    src = os.path.join(DEPS, "src")
    os.makedirs(src, exist_ok=True)
    archive = os.path.join(src, folder + (".tar.bz2" if url.endswith(".bz2") else ".tar.gz"))
    if not os.path.isfile(archive):
        log("download " + url)
        urllib.request.urlretrieve(url, archive)
    digest = hashlib.sha256(open(archive, "rb").read()).hexdigest()
    if digest != sha:
        fail("%s: sha256 %s, expected %s" % (archive, digest, sha))
    path = os.path.join(src, folder)
    if not os.path.isdir(path):
        with tarfile.open(archive) as t:
            t.extractall(src, filter="data")
    return path


def cmake_configure(src, build, oo, extra):
    run(["cmake", "-S", src, "-B", build, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
         "-DCMAKE_POLICY_VERSION_MINIMUM=3.5", "-DCMAKE_TOOLCHAIN_FILE=" + TOOLCHAIN_FILE, "-DOO_PS4_TOOLCHAIN=" + oo]
        + extra)


def build_deps(oo, force):
    stamp = os.path.join(SYSROOT, "deps.stamp")
    inputs = hashlib.sha256((open(TOOLCHAIN_FILE).read() + repr(SOURCES) + open(__file__).read()).encode()).hexdigest()
    if not force and os.path.isfile(stamp) and open(stamp).read() == inputs:
        return
    shutil.rmtree(SYSROOT, ignore_errors=True)
    mpg = fetch("mpg123")
    b = os.path.join(DEPS, "build", "mpg123")
    shutil.rmtree(b, ignore_errors=True)
    cmake_configure(os.path.join(mpg, "ports", "cmake"), b, oo,
                    ["-DCMAKE_INSTALL_PREFIX=" + SYSROOT, "-DBUILD_SHARED_LIBS=OFF", "-DBUILD_LIBOUT123=OFF",
                     "-DBUILD_PROGRAMS=OFF"])
    run(["ninja", "-C", b, "install"])
    al = fetch("openal")
    b = os.path.join(DEPS, "build", "openal")
    shutil.rmtree(b, ignore_errors=True)
    off = ["OSS", "SNDIO", "PORTAUDIO", "PULSEAUDIO", "ALSA", "JACK", "PIPEWIRE", "WAVE", "SOLARIS", "OPENSL", "OBOE",
           "COREAUDIO"]
    cmake_configure(al, b, oo,
                    ["-DCMAKE_INSTALL_PREFIX=" + SYSROOT, "-DSDL2_DIR=" + os.path.join(HERE, "cmake", "SDL2"),
                     "-DLIBTYPE=STATIC", "-DALSOFT_UTILS=OFF", "-DALSOFT_EXAMPLES=OFF", "-DALSOFT_TESTS=OFF",
                     "-DALSOFT_INSTALL_CONFIG=OFF", "-DALSOFT_INSTALL_HRTF_DATA=OFF",
                     "-DALSOFT_INSTALL_AMBDEC_PRESETS=OFF", "-DALSOFT_NO_CONFIG_UTIL=ON", "-DALSOFT_DLOPEN=OFF",
                     "-DALSOFT_RTKIT=OFF", "-DALSOFT_BACKEND_SDL2=ON", "-DALSOFT_REQUIRE_SDL2=ON"]
                    + ["-DALSOFT_BACKEND_%s=OFF" % x for x in off])
    run(["ninja", "-C", b, "install"])
    z = fetch("zlib")
    b = os.path.join(DEPS, "build", "zlib")
    shutil.rmtree(b, ignore_errors=True)
    cmake_configure(z, b, oo, ["-DCMAKE_INSTALL_PREFIX=" + SYSROOT, "-DZLIB_BUILD_EXAMPLES=OFF"])
    run(["ninja", "-C", b, "zlibstatic"])
    os.makedirs(os.path.join(SYSROOT, "lib"), exist_ok=True)
    built = next(os.path.join(b, n) for n in ("libz.a", "libzlibstatic.a") if os.path.isfile(os.path.join(b, n)))
    shutil.copyfile(built, os.path.join(SYSROOT, "lib", "libz.a"))  # (libzlibstatic.a where CMake doesn't know the system)
    for h in ("zlib.h",):
        shutil.copyfile(os.path.join(z, h), os.path.join(SYSROOT, "include", h))
    shutil.copyfile(os.path.join(b, "zconf.h"), os.path.join(SYSROOT, "include", "zconf.h"))
    un = fetch("unshield")
    b = os.path.join(DEPS, "build", "unshield")
    shutil.rmtree(b, ignore_errors=True)
    cmake_configure(un, b, oo, ["-DBUILD_STATIC=ON", "-DUSE_OUR_OWN_MD5=ON",
                                "-DZLIB_INCLUDE_DIR=" + os.path.join(SYSROOT, "include"),
                                "-DZLIB_LIBRARY=" + os.path.join(SYSROOT, "lib", "libz.a")])
    run(["ninja", "-C", b, "libunshield", "md5"])
    lib = os.path.join(SYSROOT, "lib", "libunshield.a")
    shutil.copyfile(os.path.join(b, "lib", "libunshield.a"), lib)
    # its own MD5 (USE_OUR_OWN_MD5) is an object library that only a shared libunshield takes in: added by hand
    md5 = [os.path.join(d, f) for d, _, fs in os.walk(os.path.join(b, "lib", "md5")) for f in fs if f.endswith((".o", ".obj"))]
    ar = next(os.path.join(h, "llvm-ar") for h in ("/opt/homebrew/opt/llvm/bin", "/usr/local/opt/llvm/bin", "/usr/bin")
              if os.path.isfile(os.path.join(h, "llvm-ar")))
    run([ar, "rs", lib] + md5)
    shutil.copyfile(os.path.join(un, "lib", "libunshield.h"), os.path.join(SYSROOT, "include", "libunshield.h"))
    with open(stamp, "w") as f:
        f.write(inputs)


def build_game(oo, force):
    b = os.path.join(BUILD, "revc")
    if force:
        shutil.rmtree(b, ignore_errors=True)
    cmake_configure(ROOT, b, oo,
                    ["-DSDL2_DIR=" + os.path.join(HERE, "cmake", "SDL2"),
                     "-DOPENAL_LIBRARY=" + os.path.join(SYSROOT, "lib", "libopenal.a"),
                     "-DOPENAL_INCLUDE_DIR=" + os.path.join(SYSROOT, "include", "AL"),
                     "-Dmpg123_INCLUDE_DIR=" + os.path.join(SYSROOT, "include"),
                     "-Dmpg123_LIBRARIES=" + os.path.join(SYSROOT, "lib", "libmpg123.a"),
                     "-DLIBRW_TOOLS=OFF", "-DLIBRW_INSTALL=OFF"])
    run(["ninja", "-C", b])
    return os.path.join(b, "src", "reVC.elf")


def host_tool(oo, name):
    folder = os.path.join(oo, "bin", {"darwin": "macos", "linux": "linux"}.get(sys.platform, "windows"))
    for candidate in (name, name + "-macos", name + ".exe"):
        if os.path.isfile(os.path.join(folder, candidate)):
            return os.path.join(folder, candidate)
    fail("%s not found in %s" % (name, folder))


def artwork(kind, arg):
    note = os.path.join(BUILD, kind + ".txt")
    if arg:
        if not os.path.isfile(arg):
            fail("%s image not found: %s" % (kind, arg))
        with open(note, "w") as f:
            f.write(os.path.abspath(arg) + "\n")
        return os.path.abspath(arg)
    path = open(note).read().strip() if os.path.isfile(note) else None
    return path if path and os.path.isfile(path) else None


def convert_image(src, dst, width, height):
    """Any image to a PNG of exactly width x height (macOS's sips, else ImageMagick)."""
    with open(src, "rb") as f:
        head = f.read(24)
    if head[:8] == b"\x89PNG\r\n\x1a\n" and struct.unpack(">II", head[16:24]) == (width, height):
        shutil.copyfile(src, dst)
        return
    if shutil.which("sips"):
        cmd = ["sips", "-s", "format", "png", "-z", str(height), str(width), src, "--out", dst]
    elif shutil.which("magick") or shutil.which("convert"):
        cmd = [shutil.which("magick") or shutil.which("convert"), src, "-resize", "%dx%d!" % (width, height), dst]
    else:
        fail("can't resize %s: give a %dx%d PNG or install ImageMagick" % (src, width, height))
    if subprocess.run(cmd, capture_output=True).returncode:
        fail("could not convert " + src)


def rootdir(gp4, files):
    """create-gp4 writes a fixed folder list (sce_sys, sce_module, assets/...); PkgTool needs every folder a file is in:
    the <rootdir> rewritten from the files packaged."""
    tree = {}
    for f in files:
        node = tree
        for part in f.split("/")[:-1]:
            node = node.setdefault(part, {})

    def emit(node, depth):
        out = []
        for name in sorted(node):
            pad = "\t" * depth
            if node[name]:
                out.append('%s<dir targ_name="%s">' % (pad, name))
                out += emit(node[name], depth + 1)
                out.append("%s</dir>" % pad)
            else:
                out.append('%s<dir targ_name="%s" />' % (pad, name))
        return out

    text = open(gp4, encoding="utf-8").read()
    start, end = text.index("<rootdir>"), text.index("</rootdir>")
    text = text[:start] + "<rootdir>\n" + "\n".join(emit(tree, 2)) + "\n\t" + text[end:]
    with open(gp4, "w", encoding="utf-8") as f:
        f.write(text)


def package(oo, elf, icon, background, category="gde"):
    stage = os.path.join(BUILD, "pkg", TITLE_ID)
    shutil.rmtree(stage, ignore_errors=True)
    os.makedirs(os.path.join(stage, "sce_sys", "about"))
    os.makedirs(os.path.join(stage, "sce_module"))
    env = dict(os.environ, OO_PS4_TOOLCHAIN=oo)
    run([host_tool(oo, "create-fself"), "-in=" + elf, "-out=" + os.path.join(stage, "eboot.oelf"), "--eboot",
         "eboot.bin", "--paid", PAID, "--authinfo", AUTHINFO], cwd=stage, env=env)
    os.remove(os.path.join(stage, "eboot.oelf"))
    sample = os.path.join(oo, "samples", "hello_world")
    for rel in ("sce_sys/about/right.sprx", "sce_module/libc.prx", "sce_module/libSceFios2.prx"):
        shutil.copyfile(os.path.join(sample, rel), os.path.join(stage, rel))
    files = ["eboot.bin", "sce_sys/about/right.sprx", "sce_sys/param.sfo", "sce_sys/icon0.png", "sce_module/libc.prx",
             "sce_module/libSceFios2.prx"]
    if icon:
        convert_image(icon, os.path.join(stage, "sce_sys", "icon0.png"), 512, 512)
    else:
        shutil.copyfile(os.path.join(ROOT, "res", "images", "logo_1024.png"), os.path.join(stage, "icon_src.png"))
        convert_image(os.path.join(stage, "icon_src.png"), os.path.join(stage, "sce_sys", "icon0.png"), 512, 512)
        os.remove(os.path.join(stage, "icon_src.png"))
    # no pic1.png (the background --background used to give): the system keeps it on screen over Piglet's picture
    # (Spyro's PS4 port, docs/ps4-build.md; here a black screen on firmware 13.50 while OpenOrbis's Piglet sample, which
    # has none, showed its picture - 2026-12-01)
    if background:
        log("background: not packaged (it would cover the game's picture)")
    # reVC's own files (the game copies them into /data/GTAVC at start: src/skel/sdl2/ps4.cpp)
    for folder, _, names in os.walk(os.path.join(ROOT, "gamefiles")):
        for name in names:
            src = os.path.join(folder, name)
            rel = "gamefiles/" + os.path.relpath(src, os.path.join(ROOT, "gamefiles")).replace(os.sep, "/")
            os.makedirs(os.path.dirname(os.path.join(stage, rel)), exist_ok=True)
            shutil.copyfile(src, os.path.join(stage, rel))
            files.append(rel)
    pkgtool = host_tool(oo, "PkgTool.Core")
    sfo = os.path.join("sce_sys", "param.sfo")
    run([pkgtool, "sfo_new", sfo], cwd=stage, env=env)
    # category gde: what Piglet needs (with the auth info above)
    for key, kind, size, value in (("APP_TYPE", "Integer", "4", "1"), ("APP_VER", "Utf8", "8", "01.00"),
                                   ("ATTRIBUTE", "Integer", "4", "0"), ("CATEGORY", "Utf8", "4", category),
                                   ("FORMAT", "Utf8", "4", "obs"), ("CONTENT_ID", "Utf8", "48", CONTENT_ID),
                                   ("DOWNLOAD_DATA_SIZE", "Integer", "4", "0"), ("SYSTEM_VER", "Integer", "4", "1020"),
                                   ("TITLE", "Utf8", "128", TITLE), ("TITLE_ID", "Utf8", "12", TITLE_ID),
                                   ("VERSION", "Utf8", "8", "01.00")):
        run([pkgtool, "sfo_setentry", sfo, key, "--type", kind, "--maxsize", size, "--value", value], cwd=stage, env=env)
    run([host_tool(oo, "create-gp4"), "-out", "pkg.gp4", "--content-id=" + CONTENT_ID, "--files", " ".join(files)],
        cwd=stage, env=env)
    rootdir(os.path.join(stage, "pkg.gp4"), files)
    run([pkgtool, "pkg_build", "pkg.gp4", "."], cwd=stage, env=env)
    out = os.path.join(BUILD, "pkg", CONTENT_ID + ".pkg")
    shutil.move(os.path.join(stage, CONTENT_ID + ".pkg"), out)
    log("package: %s (%.1f MB)" % (out, os.path.getsize(out) / 1e6))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("what", nargs="?", choices=["all", "deps"], default="all")
    parser.add_argument("--toolchain")
    parser.add_argument("--clean", action="store_true")
    parser.add_argument("--icon")
    parser.add_argument("--background")
    # gde (the default): a non-game application, what Piglet needs (Spyro's PS4 port: with gd, eglGetDisplay refused);
    # gd: a game, to see whether Piglet starts that way on a console
    parser.add_argument("--category", choices=["gde", "gd"], default="gde")
    args = parser.parse_args()
    oo = toolchain(args.toolchain)
    build_deps(oo, args.clean)
    if args.what == "deps":
        return
    elf = build_game(oo, args.clean)
    package(oo, elf, artwork("icon", args.icon), artwork("background", args.background), args.category)


if __name__ == "__main__":
    main()
