// *****************************************************************************
// NordLabAI - small compatibility layer between Archicad API DevKits
//
// DevKit 27 declares its exported callbacks with __ACENV_CALL / __ACDLL_CALL,
// while 28, 29 and 30 dropped those macros and use the default convention. The
// sources stay identical across versions: empty definitions here, real ones
// come from the 27 headers.
// *****************************************************************************

#ifndef NORDLABCOMPAT_HPP
#define NORDLABCOMPAT_HPP

#include <string>
#include <filesystem>

#ifndef __ACENV_CALL
#define __ACENV_CALL
#endif

#ifndef __ACDLL_CALL
#define __ACDLL_CALL
#endif

// DevKit 27 returns const char* from GS::UniString::ToCStr().Get(); 29 and 30
// compile as C++20, where the same call yields const char8_t*. One helper keeps
// the call sites identical across versions.
inline std::string	NordLabUtf8 (const char* text)
{
	return text != nullptr ? std::string (text) : std::string ();
}

#if defined(__cpp_char8_t)
inline std::string	NordLabUtf8 (const char8_t* text)
{
	return text != nullptr ? std::string (reinterpret_cast<const char*> (text)) : std::string ();
}
#endif

// std::filesystem::path::u8string() returns std::u8string under C++20 and
// std::string under C++17; both mean "the UTF-8 bytes of this path".
#if defined(__cpp_char8_t)
inline std::string	NordLabPathUtf8 (const std::filesystem::path& path)
{
	const std::u8string text = path.u8string ();
	return std::string (text.begin (), text.end ());
}
#else
inline std::string	NordLabPathUtf8 (const std::filesystem::path& path)
{
	return path.u8string ();
}
#endif

#endif // NORDLABCOMPAT_HPP
