// *****************************************************************************
// NordLabAI - settings file handling (%APPDATA%\NordLabAI\settings.json)
// *****************************************************************************

#ifndef NORDLABSETTINGS_HPP
#define NORDLABSETTINGS_HPP

#include <string>

namespace nordlab {

// Creates the data folder on first use and returns its path (UTF-8).
// This is the add-on's own service folder (settings, plan, dialog registry),
// not the user's NordLabAI root folder.
std::string	DataDir ();

// Returns the settings file contents, or "{}" when the file does not exist.
std::string	LoadSettings ();

// Writes the settings file. Returns "ok" or an error message.
std::string	SaveSettings (const std::string& json);

// Minimal reader for our own flat settings document:
// {"provider":"deepseek","url":"...","model":"..."} (keys live in NordLabSecrets)
std::string	GetJsonString (const std::string& json, const std::string& key,
						   const std::string& fallback = std::string ());

// The flat-document readers below are only used for the settings file.
// They do not try to be a general JSON parser.
bool		GetJsonBool (const std::string& json, const std::string& key, bool fallback);
int			GetJsonInt (const std::string& json, const std::string& key, int fallback);
long long	GetJsonInt64 (const std::string& json, const std::string& key, long long fallback);

// Escapes a string for embedding into JSON output of the bridge.
std::string	JsonEscape (const std::string& in);

// Plan mode keeps exactly one artefact: %APPDATA%\NordLabAI\plan.json
std::string	LoadPlan ();
std::string	SavePlan (const std::string& json);

// The single folder the AI and scenarios may access:
//   <root>\scenarios\, <root>\data\in, <root>\data\out, <root>\data\tmp, <root>\trash
// Defaults to Documents\NordLabAI; the "rootDir" setting overrides it.
std::string	DefaultRootDir ();
std::string	RootDir ();

} // namespace nordlab

#endif // NORDLABSETTINGS_HPP
