// *****************************************************************************
// NordLabAI - settings file handling
// *****************************************************************************

#include "NordLabSettings.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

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

std::string	SaveSettings (const std::string& json)
{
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

} // namespace nordlab
