// *****************************************************************************
// NordLabAI - settings file handling
// *****************************************************************************

#include "NordLabSettings.hpp"
#include "NordLabHttp.hpp"		// FromWide / ToWide
#include "NordLabSecrets.hpp"

#include <windows.h>
#include <shlobj.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#pragma comment (lib, "shell32.lib")

namespace fs = std::filesystem;

namespace nordlab {

std::string	DataDir ()
{
	const char*	appData = std::getenv ("APPDATA");
	std::string	base = (appData != nullptr) ? std::string (appData) : std::string (".");
	fs::path	dir = fs::path (base) / "NordLabAI";

	std::error_code ec;
	fs::create_directories (dir, ec);
	return dir.string ();
}

static std::string	SettingsPath ()
{
	return (fs::path (DataDir ()) / "settings.json").string ();
}

std::string	DefaultRootDir ()
{
	// The Documents folder can be redirected (OneDrive); the known folder is
	// more reliable than a hard-coded %USERPROFILE%\Documents.
	wchar_t	docs[MAX_PATH] = { 0 };
	if (SUCCEEDED (::SHGetFolderPathW (nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, docs))) {
		std::wstring dir = docs;
		if (!dir.empty ()) {
			dir += L"\\NordLabAI";
			return FromWide (dir.c_str (), (int) dir.size ());
		}
	}

	wchar_t		profile[32768] = { 0 };
	const DWORD	len = ::GetEnvironmentVariableW (L"USERPROFILE", profile, (DWORD) _countof (profile));
	if (len > 0 && len < _countof (profile)) {
		std::wstring dir = profile;
		dir += L"\\Documents\\NordLabAI";
		return FromWide (dir.c_str (), (int) dir.size ());
	}

	return (fs::path (DataDir ()) / "root").string ();
}

std::string	RootDir ()
{
	const std::string	json = LoadSettings ();
	const std::string	configured = GetJsonString (json, "rootDir", "");
	if (!configured.empty ())
		return configured;
	return DefaultRootDir ();
}

std::string	LoadSettings ()
{
	std::ifstream in (SettingsPath (), std::ios::binary);
	if (!in)
		return "{}";

	std::ostringstream ss;
	ss << in.rdbuf ();
	std::string text = ss.str ();
	if (text.empty ())
		return "{}";
	return text;
}

std::string	SaveSettings (const std::string& input)
{
	// Keys typed in Settings arrive here with the rest of the form; they go to the
	// Windows Credential Manager and never reach the file.
	int					moved = 0;
	const std::string	json = StripSecrets (input, true, &moved);

	std::ofstream out (SettingsPath (), std::ios::binary | std::ios::trunc);
	if (!out)
		return "cannot write " + SettingsPath ();

	out.write (json.data (), (std::streamsize) json.size ());
	if (!out)
		return "write failed";
	return "ok";
}

static std::string	PlanPath ()
{
	return (fs::path (DataDir ()) / "plan.json").string ();
}

std::string	LoadPlan ()
{
	std::ifstream in (PlanPath (), std::ios::binary);
	if (!in)
		return "{\"steps\":[]}";

	std::ostringstream ss;
	ss << in.rdbuf ();
	const std::string text = ss.str ();
	return text.empty () ? std::string ("{\"steps\":[]}") : text;
}

std::string	SavePlan (const std::string& json)
{
	std::ofstream out (PlanPath (), std::ios::binary | std::ios::trunc);
	if (!out)
		return "cannot write " + PlanPath ();

	out.write (json.data (), (std::streamsize) json.size ());
	if (!out)
		return "write failed";
	return "ok";
}

std::string	GetJsonString (const std::string& json, const std::string& key, const std::string& fallback)
{
	const std::string	needle = "\"" + key + "\"";
	size_t				pos = json.find (needle);
	if (pos == std::string::npos)
		return fallback;

	pos = json.find (':', pos + needle.size ());
	if (pos == std::string::npos)
		return fallback;

	pos = json.find ('"', pos + 1);
	if (pos == std::string::npos)
		return fallback;

	std::string	out;
	for (size_t i = pos + 1; i < json.size (); ++i) {
		const char c = json[i];
		if (c == '\\' && i + 1 < json.size ()) {
			const char next = json[++i];
			switch (next) {
				case 'n':	out += '\n'; break;
				case 'r':	out += '\r'; break;
				case 't':	out += '\t'; break;
				case '"':	out += '"';	break;
				case '\\':	out += '\\'; break;
				case '/':	out += '/';	break;
				default:	out += next;	break;
			}
			continue;
		}
		if (c == '"')
			return out;
		out += c;
	}
	return fallback;
}

std::string	JsonEscape (const std::string& in)
{
	std::string out;
	out.reserve (in.size () + 16);
	for (const char c : in) {
		switch (c) {
			case '"':	out += "\\\"";	break;
			case '\\':	out += "\\\\";	break;
			case '\n':	out += "\\n";	break;
			case '\r':	out += "\\r";	break;
			case '\t':	out += "\\t";	break;
			default:
				if ((unsigned char) c < 0x20) {
					char buf[8];
					std::snprintf (buf, sizeof (buf), "\\u%04x", (unsigned) (unsigned char) c);
					out += buf;
				} else {
					out += c;
				}
				break;
		}
	}
	return out;
}

static void	SkipSpaces (const std::string& json, size_t& pos)
{
	while (pos < json.size () && (json[pos] == ' ' || json[pos] == '\t' ||
								   json[pos] == '\r' || json[pos] == '\n'))
		++pos;
}

bool	GetJsonBool (const std::string& json, const std::string& key, bool fallback)
{
	const std::string	needle = "\"" + key + "\"";
	size_t				pos = json.find (needle);
	if (pos == std::string::npos)
		return fallback;
	pos = json.find (':', pos + needle.size ());
	if (pos == std::string::npos)
		return fallback;
	SkipSpaces (json, ++pos);

	if (json.compare (pos, 4, "true") == 0)
		return true;
	if (json.compare (pos, 5, "false") == 0)
		return false;

	// Tolerate the string form ("true" / "false").
	if (pos < json.size () && json[pos] == '"') {
		++pos;
		if (json.compare (pos, 4, "true") == 0)
			return true;
		if (json.compare (pos, 5, "false") == 0)
			return false;
	}
	return fallback;
}

int	GetJsonInt (const std::string& json, const std::string& key, int fallback)
{
	const long long value = GetJsonInt64 (json, key, (long long) fallback);
	if (value > 2147483647LL)
		return fallback;
	if (value < -2147483648LL)
		return fallback;
	return (int) value;
}

long long	GetJsonInt64 (const std::string& json, const std::string& key, long long fallback)
{
	const std::string	needle = "\"" + key + "\"";
	size_t				pos = json.find (needle);
	if (pos == std::string::npos)
		return fallback;
	pos = json.find (':', pos + needle.size ());
	if (pos == std::string::npos)
		return fallback;
	SkipSpaces (json, ++pos);

	// The settings page may store numbers as strings ("cacheTtlDays":"7").
	if (pos < json.size () && json[pos] == '"')
		++pos;

	bool	negative = false;
	if (pos < json.size () && json[pos] == '-') {
		negative = true;
		++pos;
	}

	if (pos >= json.size () || json[pos] < '0' || json[pos] > '9')
		return fallback;

	long long value = 0;
	while (pos < json.size () && json[pos] >= '0' && json[pos] <= '9') {
		if (value > 900000000000000000LL)
			return fallback;
		value = value * 10 + (json[pos] - '0');
		++pos;
	}
	return negative ? -value : value;
}

} // namespace nordlab
