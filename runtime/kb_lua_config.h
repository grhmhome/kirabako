/* Force-included when compiling the vendored Lua (see CMakeLists.txt): the ^ operator uses Kirabako's
 * deterministic pow so scripts compute the same bits on every platform. (The only change inside Lua's own sources is in lvm.c.)
 * llimits.h only defines luai_numpow when it is not already defined. */
#ifndef KIRABAKO_LUA_CONFIG_H
#define KIRABAKO_LUA_CONFIG_H
#include "kirabako/kb_math.h"
#define luai_numpow(L, a, b) ((void)(L), kb_pow((a), (b)))
#endif
