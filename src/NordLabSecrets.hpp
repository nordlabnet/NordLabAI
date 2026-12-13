// *****************************************************************************
// NordLabAI - API keys in the Windows Credential Manager
//
// Keys never live in settings.json: each one is a generic credential of the
// current Windows user, named "NordLabAI/<name>":
//   provider:<id>   key of a model provider (deepseek, openai, openrouter, ...)
//   search:<id>     key of a web search service (brave, tavily, serpapi, yandex)
// Every provider has its own entry, so switching the provider never sends one
// provider's key to another.
// *****************************************************************************

#ifndef NORDLABSECRETS_HPP
#define NORDLABSECRETS_HPP

#include <string>
#include <vector>

namespace nordlab {

// "" when the entry does not exist.
std::string		ReadSecret (const std::string& name);

// Stores the value; an empty value deletes the entry. False when Windows refused.
bool			WriteSecret (const std::string& name, const std::string& value);

// Names of all stored entries (without the "NordLabAI/" prefix).
std::vector<std::string>	SecretNames ();

// Provider id from a settings document ("openai-compatible" is the old "custom").
std::string		ProviderId (const std::string& settings);

// Lower-case letters, digits, "-", "_" and "." only: ids name credential entries and files.
std::string		CleanProviderId (const std::string& id);

// Base URL of one connection: settings "urls" {"<provider>": "<url>"}; the old single
// "url" still counts for the provider it was saved with. No trailing slash; "" if unknown.
std::string		ConnectionUrl (const std::string& settings, const std::string& provider);

// Local servers (Ollama, LM Studio, anything on localhost) work without a key.
bool			ConnectionNeedsKey (const std::string& provider, const std::string& url);

// The key of the model provider chosen in the settings document.
std::string		ProviderKey (const std::string& settings);

// ConnectionNeedsKey for the provider chosen in the settings document.
bool			ProviderNeedsKey (const std::string& settings);

// Moves every key still written in a settings document into the Credential
// Manager and returns the document without them (and without the "keys" status
// object the bridge adds). With overwrite = false an existing entry wins, which
// is how old backups are cleaned. *moved receives the number of keys stored.
std::string		StripSecrets (const std::string& settings, bool overwrite, int* moved);

// Settings for the pages: the file without secrets plus "keys": {"<name>": true}
// for every stored entry. Key values never cross the JS bridge.
std::string		SettingsForUi ();

// Runs once at start-up: cleans settings.json and settings.backup.json written by
// older versions. When keys were moved, settings.json gets "keysMoved": true so
// Settings can tell the user that old copies still contain them.
void			MigrateStoredSecrets ();

} // namespace nordlab

#endif // NORDLABSECRETS_HPP
