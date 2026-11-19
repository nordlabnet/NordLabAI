// *****************************************************************************
// NordLabAI - settings file handling (%APPDATA%\NordLabAI\settings.json)
// *****************************************************************************

#ifndef NORDLABSETTINGS_HPP
#define NORDLABSETTINGS_HPP

#include <string>

namespace nordlab {

// Creates the data folder on first use and returns its path (UTF-8).
std::string	DataDir ();

// Returns the settings file contents, or "{}" when the file does not exist.
std::string	LoadSettings ();

// Writes the settings file. Returns "ok" or an error message.
std::string	SaveSettings (const std::string& json);

// Minimal reader for our own flat settings document:
// {"provider":"deepseek","url":"...","apiKey":"...","model":"..."}
std::string	GetJsonString (const std::string& json, const std::string& key,
						   const std::string& fallback = std::string ());

// Escapes a string for embedding into JSON output of the bridge.
std::string	JsonEscape (const std::string& in);

// Plan mode keeps exactly one artefact: %APPDATA%\NordLabAI\plan.json
std::string	LoadPlan ();
std::string	SavePlan (const std::string& json);

} // namespace nordlab

#endif // NORDLABSETTINGS_HPP
