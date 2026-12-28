#ifndef LTXGLOBALS_H
#define LTXGLOBALS_H

#ifdef LTX_USE_NAMESPACE
#define LTX_NAMESPACE_NAME LaTeXnical
#define LTX_NAMESPACE namespace LTX_NAMESPACE_NAME {
#define LTX_END_NAMESPACE }
#else
#define LTX_NAMESPACE_NAME
#define LTX_NAMESPACE
#define LTX_END_NAMESPACE
#endif

#define LTX_VERSION_MAJOR 0
#define LTX_VERSION_MINOR 7
#define LTX_VERSION_PATCH 1

#define DEF_SETTINGS QSettings settings
#define INIT_SETTINGS(key, val) settings.setValue(key, settings.value(key, val))
#define SET_SETTINGS(key, val) settings.setValue(key, val)
#define GET_SETTINGS(key, type) qvariant_cast<type>(settings.value(key))
#define GET_SETTINGS_WITH(key, type, fail) qvariant_cast<type>(settings.value(key, fail))

#define DEF_PROP(proptype, propname) proptype m_##propname
#define DEF_PROP_FUNC(proptype, propname, funcname) \
void set##funcname(proptype propname) {             \
        m_##propname = propname;                    \
}                                                   \
    proptype propname() {                           \
        return m_##propname;                        \
}

#include <QColor>
#include <QFile>
#include <QFont>
#include <QMap>
#include <QObject>
#include <QSettings>
#include <QString>

#if defined(Q_OS_DARWIN) || defined(Q_OS_MAC)
inline const bool isDarwin = true;
#else
inline const bool isDarwin = false;
#endif

#if defined(__GNUC__)
#if defined(__llvm__)
#if defined(__clang__)
#define LTX_COMPILER_NAME "GNU/LLVM/Clang v.%d.%d.%d"
#elif defined(__APPLE_CC__)
#define LTX_COMPILER_NAME "GNU/LLVM/Applc GCC v.%d.%d.%d"
#else
#define LTX_COMPILER_NAME "GNU/LLVM/GCC v.%d.%d.%d"
#endif
#elif defined(__APPLE_CC__)
#define LTX_COMPILER_NAME "GNU/Apple GCC v.%d.%d.%d"
#elif defined(__MINGW32__) || defined(__MINGW64__)
#define LTX_COMPILER_NAME "GNU/Mingw GCC v.%d.%d.%d"
#else
#define LTX_COMPILER_NAME "GNU/GCC v.%d.%d.%d"
#endif
#define LTX_COMPILER_FORMAT __GNUC__, __GNUC_MINOR__, __GNUC_PATCHLEVEL__
#elif defined(_MSC_VER)
#define LTX_COMPILER_NAME "MSVC v.%d.%d"
#define LTX_COMPILER_FORMAT _MSC_VER / 100, _MSC_VER % 100
#elif defined(__SUNPRO_C) || defined(__SUNPRO_CC)
#if defined(__SUNPRO_C)
#define LTX_COMPILER_NAME "Sun C v.%x"
#define LTX_COMPILER_FORMAT __SUNPRO_C
#else
#define LTX_COMPILER_NAME "Sun C++ v.%x"
#define LTX_COMPILER_FORMAT __SUNPRO_CC
#endif
#elif defined(__INTEL_COMPILER)
#define LTX_COMPILER_NAME "Intel v.%d.%d"
#define LTX_COMPILER_FORMAT __INTEL_COMPILER / 100, (__INTEL_COMPILER % 100) / 10
#elif defined(__WATCOMC__)
#define LTX_COMPILER_NAME "Watcom v.%d.%d"
#define LTX_COMPILER_FORMAT __WATCOMC__ / 100, __WATCOMC__ % 100
#elif defined(__DMC__)
#define LTX_COMPILER_NAME "Digital Mars v.%x"
#define LTX_COMPILER_FORMAT __DMC__
#else
#define LTX_COMPILER_FORMAT "unknown"
#if defined(__PCC__)
#define LTX_COMPILER "Portable C v.%s"
#elif defined(__HP_cc) || defined (__HP_aCC)
#if defined(__HP_cc)
#define LTX_COMPILER "HP v.%s"
#else
#define LTX_COMPILER "HP C++ v.%s"
#endif
#elif defined(__BORLANDC__)
#define LTX_COMPILER "Borland v.%s"
#elif defined(KENC) || defined(KENCC)
#define LTX_COMPILER "Plan 9 v.%s"
#elif defined (__sgi) || defined(sgi)
#define LTX_COMPILER "MIPS v.%s"
#elif defined(__MWERKS__)
#define LTX_COMPILER "Metrowerks CodeWarrior v.%s"
#elif defined(__TURBOC__)
#define LTX_COMPILER "Borland/Turbo C v.%s"
#elif defined(__QC))
#define LTX_COMPILER "QuickC v.%s"
#elif defined(__SC__)
#define LTX_COMPILER "Symantec v.%s"
#elif defined(__ZTC__)
#define LTX_COMPILER "Zortech C v.%s"
#else
#define LTX_COMPILER "Unknown v.%s"
#endif
#endif

#if defined(__APPLE__)
#define LTX_OS "darwin"
#elif defined(__FreeBSD__)
#define LTX_OS "freebsd"
#elif defined(__NetBSD__)
#define LTX_OS "netbsd"
#elif defined(__OpenBSD__)
#define LTX_OS "openbsd"
#elif defined(__DragonFly__)
#define LTX_OS "dragonfly"
#elif defined(__linux) || defined(linux)
#define LTX_OS "linux"
#elif defined(sun) || defined(__sun)
#if defined(__SVR4) || defined(__svr4__)
#define LTX_OS "solaris"
#else
#define LTX_OS "sun"
#endif
#elif defined(__HAIKU__)
#define LTX_OS "haiku"
#elif defined(__WIN32) || defined(__WIN64)
#define LTX_OS "win32"
#elif defined(__REACTOS__)
#define LTX_OS "reactos"
#elif defined(__GNU__)
#define LTX_OS "hurd"
#elif defined(_AIX)
#define LTX_OS "aix"
#elif defined(__hpux) || defined(hpux)
#define LTX_OS "hpux"
#elif defined(__minix)
#define LTX_OS "minix"
#elif defined(PLAN9)
#define LTX_OS "plan9"
#elif defined(__QNXNTO__)
#define LTX_OS "qnx neutrino"
#elif defined(__QNX__)
#define LTX_OS "qnx"
#elif defined(_MIPS_ISA) || defined(_SGI_SOURCE)
#define LTX_OS "irix"
#elif defined(__BEOS__)
#define LTX_OS "beos"
#elif defined(__unix__)
#define LTX_OS "unix"
#elif defined(NEXTSTEP)
#define LTX_OS "nextstep"
#elif defined(OPENSTEP)
#define LTX_OS "openstep"
#elif defined(macintosh)
#define LTX_OS "mac"
#elif defined(__OS2__) || defined(OS2) || defined(_OS2)
#define LTX_OS "os2"
#elif defined(AMIGA) || defined(__amigaos__)
#define LTX_OS "amiga"
#elif defined(__MSDOS__) || defined(__DOS__) || defined(FREEDOS)
#define LTX_OS "dos"
#else
#define LTX_OS "Unknown Operating System"
#endif

#endif // LTXGLOBALS_H
