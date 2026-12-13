// *****************************************************************************
// NordLabAI - API keys in the Windows Credential Manager
// *****************************************************************************

#ifndef NOMINMAX
#define NOMINMAX		// windows.h min/max break RapidJSON
#endif

#include "NordLabSecrets.hpp"
#include "NordLabDiag.hpp"
#include "NordLabHttp.hpp"		// FromWide / ToWide
#include "NordLabSettings.hpp"

#include <windows.h>
#include <wincred.h>

#include <document.h>
#include <prettywriter.h>
#include <stringbuffer.h>

#include <filesystem>
#include <fstream>
#include <sstream>

#pragma comment (lib, "advapi32.lib")

namespace fs = std::filesystem;

namespace nordlab {

namespace {

// Tests build with their own prefix so they never touch the user's real entries.
#ifndef NORDLAB_SECRET_PREFIX
#define NORDLAB_SECRET_PREFIX L"NordLabAI/"
#endif
const wchar_t	kPrefix[] = NORDLAB_SECRET_PREFIX;

std::wstring	Target (const std::string& name)
{
	return std::wstring (kPrefix) + ToWide (name);
}

// Settings fields older versions kept in plain text, and where they go now.
// "apiKey" belongs to the provider named in the same document.
struct LegacyField {
	const char*	field;
	const char*	name;
};

const LegacyField	kSearchFields[] = {
	{ "braveKey",	"search:brave" },
	{ "tavilyKey",	"search:tavily" },
	{ "serpapiKey",	"search:serpapi" },
	{ "yandexKey",	"search:yandex" },
};

std::string	Trimmed (const std::string& s)
{
	const size_t first = s.find_first_not_of (" \t\r\n");
	if (first == std::string::npos)
		return std::string ();
	const size_t last = s.find_last_not_of (" \t\r\n");
	return s.substr (first, last - first + 1);
}

std::string	Serialize (const rapidjson::Document& doc)
{
	rapidjson::StringBuffer						buffer;
	rapidjson::PrettyWriter<rapidjson::StringBuffer>	writer (buffer);
	doc.Accept (writer);
	return std::string (buffer.GetString (), buffer.GetSize ());
}

// Moves one string member into the store. Returns true when the member can go:
// it was empty, or its value is now safely stored (or already present when
// overwrite is off). A failed write keeps the member so no key is lost.
bool	MoveMember (rapidjson::Document& doc, const char* field, const std::string& name, bool overwrite, int* moved)
{
	if (!doc.HasMember (field))
		return false;

	const rapidjson::Value& value = doc[field];
	const std::string		key = value.IsString () ? Trimmed (std::string (value.GetString (), value.GetStringLength ()))
													: std::string ();
	bool					canRemove = true;
	if (!key.empty ()) {
		if (overwrite || ReadSecret (name).empty ()) {
			canRemove = WriteSecret (name, key);
			if (canRemove)
				++*moved;
			else
				Log ("secrets: cannot store " + name);
		}
	}
	if (canRemove)
		doc.RemoveMember (field);
	return canRemove;
}

bool	ReadText (const fs::path& path, std::string* text)
{
	std::ifstream in (path, std::ios::binary);
	if (!in)
		return false;
	std::ostringstream ss;
	ss << in.rdbuf ();
	*text = ss.str ();
	return true;
}

bool	WriteText (const fs::path& path, const std::string& text)
{
	std::ofstream out (path, std::ios::binary | std::ios::trunc);
	if (!out)
		return false;
	out.write (text.data (), (std::streamsize) text.size ());
	return (bool) out;
}

std::string	WithFlag (const std::string& json, const char* flag)
{
	rapidjson::Document doc;
	doc.Parse (json.c_str ());
	if (doc.HasParseError () || !doc.IsObject ())
		return json;
	if (doc.HasMember (flag))
		doc.RemoveMember (flag);
	doc.AddMember (rapidjson::Value (flag, doc.GetAllocator ()), rapidjson::Value (true), doc.GetAllocator ());
	return Serialize (doc);
}

} // namespace

std::string	ReadSecret (const std::string& name)
{
	PCREDENTIALW cred = nullptr;
	if (!::CredReadW (Target (name).c_str (), CRED_TYPE_GENERIC, 0, &cred) || cred == nullptr)
		return std::string ();

	std::string value;
	if (cred->CredentialBlob != nullptr && cred->CredentialBlobSize > 0)
		value.assign (reinterpret_cast<const char*> (cred->CredentialBlob), cred->CredentialBlobSize);
	::CredFree (cred);
	return value;
}

bool	WriteSecret (const std::string& name, const std::string& value)
{
	const std::wstring target = Target (name);
	if (value.empty ()) {
		if (::CredDeleteW (target.c_str (), CRED_TYPE_GENERIC, 0))
			return true;
		return ::GetLastError () == ERROR_NOT_FOUND;
	}
	if (value.size () > CRED_MAX_CREDENTIAL_BLOB_SIZE)
		return false;

	std::wstring	user = L"NordLabAI";
	std::wstring	comment = L"NordLabAI API key";
	CREDENTIALW		cred = {};
	cred.Type = CRED_TYPE_GENERIC;
	cred.TargetName = const_cast<LPWSTR> (target.c_str ());
	cred.Comment = &comment[0];
	cred.CredentialBlobSize = (DWORD) value.size ();
	cred.CredentialBlob = reinterpret_cast<LPBYTE> (const_cast<char*> (value.data ()));
	cred.Persist = CRED_PERSIST_LOCAL_MACHINE;
	cred.UserName = &user[0];
	return ::CredWriteW (&cred, 0) != FALSE;
}

std::vector<std::string>	SecretNames ()
{
	std::vector<std::string>	names;
	DWORD						count = 0;
	PCREDENTIALW*				creds = nullptr;
	const std::wstring			filter = std::wstring (kPrefix) + L"*";
	if (!::CredEnumerateW (filter.c_str (), 0, &count, &creds) || creds == nullptr)
		return names;

	const size_t prefixLength = wcslen (kPrefix);
	for (DWORD i = 0; i < count; ++i) {
		const std::wstring target = creds[i]->TargetName != nullptr ? creds[i]->TargetName : L"";
		if (target.size () > prefixLength && creds[i]->Type == CRED_TYPE_GENERIC)
			names.push_back (FromWide (target.c_str () + prefixLength, (int) (target.size () - prefixLength)));
	}
	::CredFree (creds);
	return names;
}

std::string	CleanProviderId (const std::string& id)
{
	if (id == "openai-compatible")
		return "custom";
	std::string safe;
	for (const char c : id)
		if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')
			safe += c;
	return safe;
}

std::string	ProviderId (const std::string& settings)
{
	const std::string id = CleanProviderId (GetJsonString (settings, "provider", "deepseek"));
	return id.empty () ? std::string ("deepseek") : id;
}

std::string	ConnectionUrl (const std::string& settings, const std::string& provider)
{
	std::string url;
	const size_t skip = (settings.compare (0, 3, "\xEF\xBB\xBF") == 0) ? 3 : 0;
	rapidjson::Document doc;
	doc.Parse (settings.c_str () + skip);
	if (!doc.HasParseError () && doc.IsObject () && doc.HasMember ("urls") && doc["urls"].IsObject ()) {
		const rapidjson::Value& urls = doc["urls"];
		if (urls.HasMember (provider.c_str ()) && urls[provider.c_str ()].IsString ())
			url = urls[provider.c_str ()].GetString ();
	}
	if (url.empty () && provider == ProviderId (settings))
		url = GetJsonString (settings, "url", "");
	url = Trimmed (url);
	while (!url.empty () && url.back () == '/')
		url.pop_back ();
	return url;
}

bool	ConnectionNeedsKey (const std::string& provider, const std::string& rawUrl)
{
	if (provider == "ollama" || provider == "lmstudio")
		return false;

	std::string url = rawUrl;
	for (char& c : url)
		c = (char) tolower ((unsigned char) c);
	for (const char* local : { "://localhost", "://127.", "://[::1]", "://0.0.0.0" })
		if (url.find (local) != std::string::npos)
			return false;
	return true;
}

std::string	ProviderKey (const std::string& settings)
{
	return ReadSecret ("provider:" + ProviderId (settings));
}

bool	ProviderNeedsKey (const std::string& settings)
{
	const std::string provider = ProviderId (settings);
	return ConnectionNeedsKey (provider, ConnectionUrl (settings, provider));
}

std::string	StripSecrets (const std::string& settings, bool overwrite, int* moved)
{
	int count = 0;
	if (moved != nullptr)
		*moved = 0;

	// A file saved by hand in Notepad may start with a UTF-8 byte order mark.
	const size_t			skip = (settings.compare (0, 3, "\xEF\xBB\xBF") == 0) ? 3 : 0;
	rapidjson::Document doc;
	doc.Parse (settings.c_str () + skip);
	if (doc.HasParseError () || !doc.IsObject ())
		return settings;

	bool changed = false;
	if (doc.HasMember ("apiKey"))
		changed |= MoveMember (doc, "apiKey", "provider:" + ProviderId (settings), overwrite, &count);
	for (const LegacyField& legacy : kSearchFields)
		if (doc.HasMember (legacy.field))
			changed |= MoveMember (doc, legacy.field, legacy.name, overwrite, &count);
	if (doc.HasMember ("keys")) {
		doc.RemoveMember ("keys");
		changed = true;
	}

	if (moved != nullptr)
		*moved = count;
	return changed ? Serialize (doc) : settings;
}

std::string	SettingsForUi ()
{
	const std::string	stored = LoadSettings ();
	int					moved = 0;
	const std::string	clean = StripSecrets (stored, true, &moved);
	if (clean != stored)
		SaveSettings (moved > 0 ? WithFlag (clean, "keysMoved") : clean);

	rapidjson::Document doc;
	doc.Parse (clean.c_str ());
	if (doc.HasParseError () || !doc.IsObject ())
		doc.SetObject ();

	rapidjson::Value keys (rapidjson::kObjectType);
	for (const std::string& name : SecretNames ())
		keys.AddMember (rapidjson::Value (name.c_str (), doc.GetAllocator ()), rapidjson::Value (true), doc.GetAllocator ());
	if (doc.HasMember ("keys"))
		doc.RemoveMember ("keys");
	doc.AddMember ("keys", keys, doc.GetAllocator ());
	if (moved > 0 && !doc.HasMember ("keysMoved"))
		doc.AddMember ("keysMoved", true, doc.GetAllocator ());
	return Serialize (doc);
}

void	MigrateStoredSecrets ()
{
	const std::string	stored = LoadSettings ();
	int					moved = 0;
	const std::string	clean = StripSecrets (stored, true, &moved);
	if (clean != stored) {
		SaveSettings (moved > 0 ? WithFlag (clean, "keysMoved") : clean);
		Log ("secrets: moved " + std::to_string (moved) + " key(s) out of settings.json");
	}

	// Import keeps the previous file as settings.backup.json; old ones still hold keys.
	const fs::path	backup = fs::path (DataDir ()) / "settings.backup.json";
	std::string		text;
	if (ReadText (backup, &text)) {
		int				backupMoved = 0;
		const std::string cleanBackup = StripSecrets (text, false, &backupMoved);
		if (cleanBackup != text && WriteText (backup, cleanBackup))
			Log ("secrets: cleaned settings.backup.json");
	}
}

} // namespace nordlab
