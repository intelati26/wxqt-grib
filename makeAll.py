#!/usr/bin/env python3
#
#
# build project from scratch
#
# TODO FIXME options to rebuild meson only and resources
#
# if downloading zip for git clone for first time
# run this to fully setup and run
# after, just run "./run.bash"
#

import argparse
import glob
import os.path
import os
from pathlib import Path
import shutil
import sys
import subprocess
from subprocess import Popen, PIPE
from typing import Tuple, List

# positioning
proHeader: str = """QT += core gui network widgets opengl openglwidgets
CONFIG += c++2a
DEFINES += QT_DEPRECATED_WARNINGS
INCLUDEPATH += src

# Qt 6.8 or newer (Debian 13 "trixie" has it; the packages are built with 6.11). Code that uses an API Qt deprecated up to 6.8 does not compile.
!versionAtLeast(QT_VERSION, 6.8.0): error("wxqt needs Qt 6.8 or newer (this is Qt $$QT_VERSION)")
DEFINES += QT_DISABLE_DEPRECATED_BEFORE=0x060800

CONFIG(debug, debug|release) {
    DESTDIR = build/debug
}
CONFIG(release, debug|release) {
    DESTDIR = build/release
}

# The offline background map (docs/offline-basemap.md), only when MapLibre Native Qt is installed somewhere: qmake6 MAPLIBRE_DIR=/where/it/is
isEmpty(MAPLIBRE_DIR): MAPLIBRE_DIR = $$(MAPLIBRE_DIR)   # (or the environment variable of that name: CI sets it)
!isEmpty(MAPLIBRE_DIR) {
    QT += opengl
    DEFINES += WXQT_MAPLIBRE MLN_RENDER_BACKEND_OPENGL=1
    INCLUDEPATH += $$MAPLIBRE_DIR/include
    LIBS += -L$$MAPLIBRE_DIR/lib -lQMapLibre
    unix: QMAKE_RPATHDIR += $$MAPLIBRE_DIR/lib
}

OBJECTS_DIR = $$DESTDIR/.obj
MOC_DIR = $$DESTDIR/.moc
RCC_DIR = $$DESTDIR/.qrc
UI_DIR = $$DESTDIR/.u

SOURCES += \\
"""

# Embedded Chromium (QtWebEngine) is optional: it is only used for the two
# preview panes on the Observation Sites screen, and it accounts for most of
# the size of a portable package. The default ("lite") build leaves it out;
# ./makeAll.py --webengine builds with it.
webEngineHeader: str = """QT += webenginewidgets
DEFINES += WXQT_WEBENGINE
"""

proFooter: str = """
# the .om decoder (src/external/omfile, TurboPFor) uses SSE4.1 intrinsics; ARM maps them through its own header
!win32-msvc*:contains(QT_ARCH, x86_64) {
    QMAKE_CFLAGS += -msse4.1
}
# Window::releaseFromOwner calls SetWindowLongPtr (user32): the import library is not on the link line by itself
win32 {
    LIBS += -luser32
}

# MSVC x64 has the SSE4.1 intrinsics without a flag but does not define __SSE2__, __SSSE3__ or __SSE4_1__, which the decoder tests for (without it, it compiles a fallback that does not build)
win32-msvc*:contains(QT_ARCH, x86_64) {
    QMAKE_CFLAGS += /D__SSE2__=1 /D__SSSE3__=1 /D__SSE4_1__=1
}

# MSVC (Windows packages): debug info in a separate wxqt.pdb, kept as a CI artifact so the address in a crash log can be
# resolved to a function. It does not change the generated code (the optimiser options are re-stated).
win32-msvc* {
    QMAKE_CXXFLAGS_RELEASE += /Z7
    QMAKE_LFLAGS_RELEASE += /DEBUG /OPT:REF /OPT:ICF
    # the CI build sets WXQT_SCCACHE: the compiler is then run through sccache (a compile of an unchanged file is taken from its cache)
    WXQT_SC = $$(WXQT_SCCACHE)
    !isEmpty(WXQT_SC) {
        QMAKE_CXX = sccache $$QMAKE_CXX
        # qmake's MSVC makefile compiles files in batches (one cl for many sources): sccache will not cache those ("multiple input files"), so one cl for each file
        CONFIG += no_batch
    }
}

# Default rules for deployment.
qnx: target.path = /tmp/$${TARGET}/bin
else: unix:!android: target.path = /opt/$${TARGET}/bin
!isEmpty(target.path): INSTALLS += target
"""


#
# helper function to run command
#
def runMe(cmd: str) -> Tuple[str, str, int]:
    p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, shell=True)
    output, err = p.communicate()
    exitCode = p.wait()
    return output.decode("utf-8"), err.decode("utf-8"), exitCode


def run(command: str):
    process = Popen(command, stdout=PIPE, shell=True)
    while True:
        assert process.stdout is not None
        line = process.stdout.readline().decode("utf-8").rstrip()
        if not line:
            break
        yield line


def compilerCache() -> str:
    # the compiler cache on the path, if any: sccache first (it also does MSVC), else ccache; "" when there is none
    for name in ("sccache", "ccache"):
        if shutil.which(name):
            return name
    return ""


def makePro(extraFooter: str = "\n", webEngine: bool = False) -> None:
    # real sources only: not backup copies (MainWindow.cpp.backup) and not the stand-alone demos, which have a main() of their own
    standalone = {"src/weather_graph_demo.cpp", "src/weather_graph_example.cpp"}
    # glob returns backslashes on Windows, so compare with forward slashes
    cppFiles: List[str] = [f for f in glob.glob("src/*.cpp") + glob.glob("src/*/*.c*") + glob.glob("src/external/omfile/*.c") + glob.glob("src/external/aec/*.c")
                           if f.endswith((".c", ".cpp")) and f.replace("\\", "/") not in standalone]
    headerFiles: List[str] = glob.glob("src/*/*.h")
    proTargetFile: str = "wxqt.pro"
    with open(proTargetFile, "w") as fh:
        fh.write(proHeader)
        if webEngine:
            fh.write(webEngineHeader)
        for cpp in sorted(cppFiles):
            fh.write(" " * 4 + cpp + " \\" + '\n')

        fh.write("\nHEADERS += \\" + "\n")
        for f in sorted(headerFiles):
            fh.write(" " * 4 + f + " \\" + '\n')

        # RESOURCES = resourceCreation/res.qrc resourceCreation/images.qrc
        qrcFiles: List[str] = glob.glob("resourceCreation/*.qrc") + glob.glob("help/*.qrc")
        fh.write("\nRESOURCES += \\" + "\n")
        for qrc in sorted(qrcFiles):
            fh.write(" " * 4 + qrc + " \\" + '\n')

        fh.write(proFooter)
        fh.write(extraFooter)


if __name__ == "__main__":
    # for path in run("ping -c 5 google.com"):
    #     print(path)

    parser = argparse.ArgumentParser()
    parser.add_argument('--singleThread', action='store_true')
    parser.add_argument('--pro', action='store_true')
    parser.add_argument('--qt5', action='store_true')
    parser.add_argument('--gcc', action='store_true')
    parser.add_argument('--cache', action='store_true',
                        help='run the compilers through sccache or ccache, whichever is installed (a compile of an unchanged file comes from its cache); nothing changes when neither is')
    parser.add_argument('--webengine', action='store_true',
                        help='include the embedded QtWebEngine browser (bigger; adds the Observation Sites web previews)')
    args = parser.parse_args()

    #
    # "build" dir - remove
    #
    if not args.pro:
        buildDir: str = "build"
        if Path(buildDir).is_dir():
            shutil.rmtree(buildDir)

    #
    # resource creation
    #
    if not args.pro:
        os.chdir("resourceCreation")
        out, err, returnCode = runMe("./createResourcesImage.py")
        out, err, returnCode = runMe("./createResourcesRes.py")
        os.chdir("..")

    #
    # make pro file
    #
    footer: str = "\n" if not args.gcc else "QMAKE_CXX = g++\n"
    if args.cache:
        launcher: str = compilerCache()
        if launcher:
            print("compiling through", launcher)
            footer += f"QMAKE_CXX = {launcher} $$QMAKE_CXX\nQMAKE_CC = {launcher} $$QMAKE_CC\nwin32-msvc*: CONFIG += no_batch\n"   # (MSVC's makefile compiles many files in one cl, which a cache will not take)
        else:
            print("--cache: neither sccache nor ccache is installed, compiling as usual")
    makePro(footer, webEngine=args.webengine)

    #
    # configure with qmake
    #
    qmakeCommand: str = "qmake6"

    osfile: str = "/etc/os-release"
    if os.path.exists(osfile):
        osFileData = open(osfile).read()
        if "Fedora Linux" in osFileData or "FreeBSD" in osFileData:
            qmakeCommand = "qmake-qt5"
        elif "MSYS2" in osFileData:
            qmakeCommand = "qmake6"

    if args.qt5:
        qmakeCommand = "qmake"

    out, err, returnCode = runMe(qmakeCommand)
    print(qmakeCommand, ":", out, err)
    if returnCode != 0:
        print("exit on qmake failure")
        sys.exit(returnCode)

    if args.pro:
        sys.exit(0)

    #
    # build project
    #
    runArg: str = ""
    if args.singleThread:
        runArg = " 1"
    os.system(os.getcwd() + "/run.bash" + runArg)
    # out, err, returnCode = runMe("./run.bash" + runArg)
    # print(returnCode, ":", out + err)
