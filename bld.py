if __name__ == "__main__":
    import sys, subprocess # noqa : E401
    sys.argv[0:1] = [sys.executable, "-m", "SCons", "-f", __file__]
    sys.exit(subprocess.run(sys.argv).returncode)

################################################################################

import scons_msvc_env as msvc_env

env = msvc_env.MsvcEnvironment()
env.set_build_dir("src", "build")
env.Append(CPPPATH=[".", "md4c/src"])
env.Append(CPPDEFINES=["_NO_CRT_STDIO_INLINE", "_CRT_SECURE_NO_WARNINGS"])
#env.Append(CPPDEFINES=["ACTIVATE_TRACES"])

#-------------------------------------------------------------------------------

env_md4c = env.Clone()
env_md4c.Append(
    CPPDEFINES=[
        "MD4C_USE_ASCII",
        "MD4C_VERBATIM_ENTITIES",
        "MD4C_SUPPRESS_LOG",
        ]
    )
env_md4c.Append(
    CCFLAGS=[
        "/wd4100",
        "/wd4201",
        "/wd4244",
        "/wd4310",
        "/wd4701",
        "/wd4702",
        ]
    )
md4c_src = [
    "md4c/src/md4c.c",
    "md4c/src/md4c-html.c",
    ]
objs = env_md4c.Object(source=md4c_src)

#-------------------------------------------------------------------------------

env.use_pch()
env.adapt_for_dll()
env["SHLIBSUFFIX"] = ".wlx64"

src = [
    "min_alloc.cpp",
    "md2html.cpp",
    "mkdn_wlx.cpp",
    ]
objs += env.Object(source=src)
objs = env.PatchPchSym(source=objs)


libs = [
    env.ntdll_lib(),
    "kernel32.lib",
    "user32.lib",
    "shell32.lib",
    "ole32.lib",
    "oleaut32.lib",
    "uuid.lib",
    ]

dll, *_ = env.SharedLibrary("mkdn_wlx.wlx64", objs, LIBS=libs)

if env.sqaub_applicable():
    sdll = env.Squab(None, dll)
    env.Default(sdll)
env.install_relative_to_parent_dir("bin", dll)

################################################################################
