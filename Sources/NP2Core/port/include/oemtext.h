/*
 * NP2A port layer: OEM text conversion. The port's OEM character set is UTF-8
 * (OSLANG_UTF8).
 */

#pragma once

#include <codecnv/codecnv.h>

#define oemtext_oemtosjis(a, b, c, d)	codecnv_utf8tosjis(a, b, c, d)
#define oemtext_sjistooem(a, b, c, d)	codecnv_sjistoutf8(a, b, c, d)

#ifdef __cplusplus
#include <string>
namespace std
{
	typedef string oemstring;
}
#endif
