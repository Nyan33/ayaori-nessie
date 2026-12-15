/* SPDX-License-Identifier: GPL-3.0-only
 * For symbols DEFINED by the editor module, not by the processor.
 * Companion targets must not define AY_BUILD_V2 or AY_BUILD_PLUGIN.
 * Use extern "C" in C++; only C types cross this boundary. */
#ifndef AYAORI_AY_EDITOR_EXPORT_H
#define AYAORI_AY_EDITOR_EXPORT_H
#if defined(_WIN32) && defined(AY_BUILD_EDITOR)
# define AY_EDITOR_EXPORT __declspec(dllexport)
#elif defined(__GNUC__) && defined(AY_BUILD_EDITOR)
# define AY_EDITOR_EXPORT __attribute__((visibility("default")))
#else
# define AY_EDITOR_EXPORT
#endif
#endif
