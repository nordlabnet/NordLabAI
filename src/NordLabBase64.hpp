// *****************************************************************************
// NordLabAI - base64 helpers
//
// Request bodies travel from the page to C++ as base64: the bridge hands us a
// plain JS string, and a hand-written JSON unescape silently corrupted payloads
// (quotes, \uXXXX, backslashes) - "bad JSON from provider" at the other end.
// *****************************************************************************

#ifndef NORDLABBASE64_HPP
#define NORDLABBASE64_HPP

#include <string>

namespace nordlab {

inline std::string	Base64Decode (const std::string& in)
{
	static const char*	kAlphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

	int	table[256];
	for (int i = 0; i < 256; ++i)
		table[i] = -1;
	for (int i = 0; i < 64; ++i)
		table[(unsigned char) kAlphabet[i]] = i;

	std::string	out;
	out.reserve (in.size () * 3 / 4 + 3);

	int		value = 0;
	int		bits = -8;
	for (const char c : in) {
		if (c == '=')
			break;
		const int d = table[(unsigned char) c];
		if (d < 0)
			continue;			// skip whitespace and line breaks
		value = (value << 6) | d;
		bits += 6;
		if (bits >= 0) {
			out += (char) ((value >> bits) & 0xFF);
			bits -= 8;
		}
	}
	return out;
}

} // namespace nordlab

#endif // NORDLABBASE64_HPP
