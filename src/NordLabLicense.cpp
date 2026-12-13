// *****************************************************************************
// NordLabAI - commercial license (implementation)
// *****************************************************************************

#include "APIEnvir.h"		// pulls in <windows.h> through Win32Interface.hpp
#include "NordLabLicense.hpp"
#include "NordLabLicenseKey.h"
#include "NordLabDiag.hpp"
#include "NordLabHttp.hpp"
#include "NordLabLocalization.hpp"
#include "NordLabSettings.hpp"

#include <bcrypt.h>

#include <document.h>
#include <stringbuffer.h>
#include <writer.h>

#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

#pragma comment (lib, "bcrypt.lib")
#pragma comment (lib, "advapi32.lib")

// Address of the license server, e.g. "https://license.example.com". Empty = not
// configured yet: the add-on then runs the 14-day trial locally. For tests the
// settings file can point elsewhere: "licenseServer": "http://127.0.0.1:8787".
#ifndef NORDLAB_LICENSE_SERVER
#define NORDLAB_LICENSE_SERVER ""
#endif

// Page with the prices ("Buy" button). Settings may override it with "licenseBuyUrl".
#ifndef NORDLAB_BUY_URL
#define NORDLAB_BUY_URL ""
#endif

namespace fs = std::filesystem;

namespace nordlab {

namespace {

constexpr int		kMajor = 2;					// licenses for 2.x open every 2.x build
constexpr long long	kTrialSeconds = 14LL * 86400;
constexpr long long	kValidateSeconds = 30LL * 86400;
constexpr long long	kClockSlack = 86400;		// a clock may be off by a day without penalty
constexpr int		kHttpTimeoutMs = 20000;

// --- small helpers ---------------------------------------------------------------

long long	Now ()
{
	return (long long) std::time (nullptr);
}

std::string	Hex (const std::vector<BYTE>& bytes)
{
	static const char digits[] = "0123456789abcdef";
	std::string out;
	for (BYTE b : bytes) {
		out += digits[b >> 4];
		out += digits[b & 15];
	}
	return out;
}

bool	Sha256 (const void* data, std::size_t size, std::vector<BYTE>* digest)
{
	BCRYPT_ALG_HANDLE	alg = nullptr;
	if (!BCRYPT_SUCCESS (::BCryptOpenAlgorithmProvider (&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0)))
		return false;
	DWORD objLen = 0, hashLen = 0, got = 0;
	bool ok = BCRYPT_SUCCESS (::BCryptGetProperty (alg, BCRYPT_OBJECT_LENGTH, (PUCHAR) &objLen, sizeof (objLen), &got, 0)) &&
			  BCRYPT_SUCCESS (::BCryptGetProperty (alg, BCRYPT_HASH_LENGTH, (PUCHAR) &hashLen, sizeof (hashLen), &got, 0));
	if (ok) {
		std::vector<BYTE>	object (objLen);
		BCRYPT_HASH_HANDLE	hash = nullptr;
		digest->assign (hashLen, 0);
		ok = BCRYPT_SUCCESS (::BCryptCreateHash (alg, &hash, object.data (), objLen, nullptr, 0, 0));
		if (ok) {
			ok = BCRYPT_SUCCESS (::BCryptHashData (hash, (PUCHAR) data, (ULONG) size, 0)) &&
				 BCRYPT_SUCCESS (::BCryptFinishHash (hash, digest->data (), hashLen, 0));
			::BCryptDestroyHash (hash);
		}
	}
	::BCryptCloseAlgorithmProvider (alg, 0);
	return ok;
}

std::string	B64UrlEncode (const std::string& in)
{
	static const char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
	std::string out;
	std::size_t i = 0;
	for (; i + 2 < in.size (); i += 3) {
		const unsigned v = ((unsigned char) in[i] << 16) | ((unsigned char) in[i + 1] << 8) | (unsigned char) in[i + 2];
		out += table[(v >> 18) & 63]; out += table[(v >> 12) & 63]; out += table[(v >> 6) & 63]; out += table[v & 63];
	}
	if (i + 1 == in.size ()) {
		const unsigned v = (unsigned char) in[i] << 16;
		out += table[(v >> 18) & 63]; out += table[(v >> 12) & 63];
	} else if (i + 2 == in.size ()) {
		const unsigned v = ((unsigned char) in[i] << 16) | ((unsigned char) in[i + 1] << 8);
		out += table[(v >> 18) & 63]; out += table[(v >> 12) & 63]; out += table[(v >> 6) & 63];
	}
	return out;
}

bool	B64UrlDecode (const std::string& in, std::string* out)
{
	out->clear ();
	unsigned	buffer = 0;
	int			bits = 0;
	for (char c : in) {
		int v;
		if (c >= 'A' && c <= 'Z') v = c - 'A';
		else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
		else if (c >= '0' && c <= '9') v = c - '0' + 52;
		else if (c == '-' || c == '+') v = 62;
		else if (c == '_' || c == '/') v = 63;
		else if (c == '=' || c == '\r' || c == '\n' || c == ' ') continue;
		else return false;
		buffer = (buffer << 6) | (unsigned) v;
		bits += 6;
		if (bits >= 8) {
			bits -= 8;
			*out += (char) ((buffer >> bits) & 0xFF);
		}
	}
	return true;
}

// "2027-01-24T10:00:00.000Z" -> unix seconds (UTC); 0 when it is not a date.
long long	ParseIso (const std::string& s)
{
	int y = 0, mo = 0, d = 0, h = 0, mi = 0, sec = 0;
	if (std::sscanf (s.c_str (), "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &sec) < 3 || y < 2000)
		return 0;
	std::tm tm = {};
	tm.tm_year = y - 1900; tm.tm_mon = mo - 1; tm.tm_mday = d;
	tm.tm_hour = h; tm.tm_min = mi; tm.tm_sec = sec;
	return (long long) _mkgmtime (&tm);
}

std::string	FormatIso (long long t)
{
	const std::time_t	tt = (std::time_t) t;
	std::tm				tm = {};
	gmtime_s (&tm, &tt);
	char buffer[32];
	std::strftime (buffer, sizeof (buffer), "%Y-%m-%dT%H:%M:%SZ", &tm);
	return buffer;
}

std::string	ReadFile (const fs::path& path)
{
	std::ifstream in (path, std::ios::binary);
	if (!in)
		return std::string ();
	std::ostringstream text;
	text << in.rdbuf ();
	return text.str ();
}

bool	WriteFile (const fs::path& path, const std::string& text)
{
	const fs::path	temp = path.string () + ".tmp";
	{
		std::ofstream out (temp, std::ios::binary | std::ios::trunc);
		if (!out)
			return false;
		out << text;
		if (!out)
			return false;
	}
	std::error_code ec;
	fs::rename (temp, path, ec);
	return !ec;
}

fs::path	LicensePath () { return fs::path (DataDir ()) / "license.json"; }
fs::path	StatePath () { return fs::path (DataDir ()) / "license-state.json"; }

// Registry value under HKCU\Software\NordLab\NordLabAI (64-bit view) or HKLM for the
// key the installer leaves.
// The installer may write either registry view, so both are read (64-bit first).
std::wstring	RegString (HKEY root, const wchar_t* value)
{
	for (REGSAM view : { (REGSAM) KEY_WOW64_64KEY, (REGSAM) KEY_WOW64_32KEY }) {
		HKEY	key = nullptr;
		if (::RegOpenKeyExW (root, L"Software\\NordLab\\NordLabAI", 0, KEY_READ | view, &key) != ERROR_SUCCESS)
			continue;
		wchar_t	buffer[256] = { 0 };
		DWORD	size = sizeof (buffer) - sizeof (wchar_t);
		DWORD	type = 0;
		std::wstring out;
		if (::RegQueryValueExW (key, value, nullptr, &type, (LPBYTE) buffer, &size) == ERROR_SUCCESS && type == REG_SZ)
			out = buffer;
		::RegCloseKey (key);
		if (!out.empty ())
			return out;
	}
	return std::wstring ();
}

long long	RegTrialStart ()
{
	HKEY key = nullptr;
	if (::RegOpenKeyExW (HKEY_CURRENT_USER, L"Software\\NordLab\\NordLabAI", 0, KEY_READ, &key) != ERROR_SUCCESS)
		return 0;
	unsigned long long	value = 0;
	DWORD				size = sizeof (value);
	DWORD				type = 0;
	long long			out = 0;
	if (::RegQueryValueExW (key, L"TrialStart", nullptr, &type, (LPBYTE) &value, &size) == ERROR_SUCCESS && type == REG_QWORD)
		out = (long long) value;
	::RegCloseKey (key);
	return out;
}

void	RegSetTrialStart (long long t)
{
	HKEY key = nullptr;
	if (::RegCreateKeyExW (HKEY_CURRENT_USER, L"Software\\NordLab\\NordLabAI", 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS)
		return;
	const unsigned long long value = (unsigned long long) t;
	::RegSetValueExW (key, L"TrialStart", 0, REG_QWORD, (const BYTE*) &value, sizeof (value));
	::RegCloseKey (key);
}

// --- this machine ----------------------------------------------------------------
// Three independent prints; the server and the check below accept a machine when
// two of them match, so a renamed PC or a new disk keeps its license.

std::string	PrintOf (const std::wstring& value, const char* salt)
{
	if (value.empty ())
		return std::string (32, '0');
	const std::string	text = std::string ("nordlabai|") + salt + "|" + FromWide (value.c_str (), (int) value.size ());
	std::vector<BYTE>	digest;
	if (!Sha256 (text.data (), text.size (), &digest))
		return std::string (32, '0');
	return Hex (digest).substr (0, 32);
}

std::wstring	MachineGuid ()
{
	HKEY	key = nullptr;
	if (::RegOpenKeyExW (HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", 0, KEY_READ | KEY_WOW64_64KEY, &key) != ERROR_SUCCESS)
		return std::wstring ();
	wchar_t	buffer[128] = { 0 };
	DWORD	size = sizeof (buffer) - sizeof (wchar_t);
	std::wstring out;
	if (::RegQueryValueExW (key, L"MachineGuid", nullptr, nullptr, (LPBYTE) buffer, &size) == ERROR_SUCCESS)
		out = buffer;
	::RegCloseKey (key);
	return out;
}

std::wstring	ComputerName ()
{
	wchar_t	buffer[256] = { 0 };
	DWORD	size = 255;
	if (!::GetComputerNameExW (ComputerNamePhysicalDnsHostname, buffer, &size))
		return std::wstring ();
	std::wstring name (buffer);
	for (auto& c : name)
		c = (wchar_t) ::towupper (c);
	return name;
}

std::wstring	SystemVolumeSerial ()
{
	wchar_t windows[MAX_PATH] = { 0 };
	if (::GetWindowsDirectoryW (windows, MAX_PATH) < 3)
		return std::wstring ();
	const std::wstring root = std::wstring (windows, 3);	// "C:\"
	DWORD serial = 0;
	if (!::GetVolumeInformationW (root.c_str (), nullptr, 0, &serial, nullptr, nullptr, nullptr, 0))
		return std::wstring ();
	return std::to_wstring ((unsigned long) serial);
}

struct Machine {
	std::string fp[3];
	std::string name;		// shown in the seat list of the website
};

const Machine&	ThisMachine ()
{
	static const Machine machine = [] () {
		Machine m;
		m.fp[0] = PrintOf (MachineGuid (), "guid");
		const std::wstring computer = ComputerName ();
		m.fp[1] = PrintOf (computer, "name");
		m.fp[2] = PrintOf (SystemVolumeSerial (), "disk");
		m.name = FromWide (computer.c_str (), (int) computer.size ());
		return m;
	} ();
	return machine;
}

std::string	FingerprintJson ()
{
	const Machine& m = ThisMachine ();
	return "[\"" + m.fp[0] + "\",\"" + m.fp[1] + "\",\"" + m.fp[2] + "\"]";
}

// --- license files -----------------------------------------------------------------

struct License {
	bool		valid = false;		// signature, product, version and machine all fine
	std::string	error;				// why not, when the file exists but is not valid
	std::string	type;				// "license" | "trial"
	std::string	edition;
	std::string	key;
	std::string	email;
	int			seats = 0;
	int			major = 0;
	long long	expires = 0;		// 0 = never
};

bool	VerifySignature (const std::string& payload, const std::string& signature)
{
	if (signature.size () != 64)
		return false;

	std::vector<BYTE> digest;
	if (!Sha256 (payload.data (), payload.size (), &digest))
		return false;

	BCRYPT_ALG_HANDLE	alg = nullptr;
	if (!BCRYPT_SUCCESS (::BCryptOpenAlgorithmProvider (&alg, BCRYPT_ECDSA_P256_ALGORITHM, nullptr, 0)))
		return false;

	std::vector<BYTE>	blob (sizeof (BCRYPT_ECCKEY_BLOB) + 64);
	BCRYPT_ECCKEY_BLOB*	header = reinterpret_cast<BCRYPT_ECCKEY_BLOB*> (blob.data ());
	header->dwMagic = BCRYPT_ECDSA_PUBLIC_P256_MAGIC;
	header->cbKey = 32;
	std::memcpy (blob.data () + sizeof (BCRYPT_ECCKEY_BLOB), kNordLabLicensePublicKey, 64);

	BCRYPT_KEY_HANDLE	key = nullptr;
	bool				ok = false;
	if (BCRYPT_SUCCESS (::BCryptImportKeyPair (alg, nullptr, BCRYPT_ECCPUBLIC_BLOB, &key, blob.data (), (ULONG) blob.size (), 0))) {
		ok = BCRYPT_SUCCESS (::BCryptVerifySignature (key, nullptr, digest.data (), (ULONG) digest.size (),
													   (PUCHAR) signature.data (), (ULONG) signature.size (), 0));
		::BCryptDestroyKey (key);
	}
	::BCryptCloseAlgorithmProvider (alg, 0);
	return ok;
}

std::string	JsonStr (const rapidjson::Value& o, const char* name)
{
	return (o.HasMember (name) && o[name].IsString ()) ? std::string (o[name].GetString (), o[name].GetStringLength ()) : std::string ();
}

License	ParseLicense (const std::string& text)
{
	License lic;
	rapidjson::Document file;
	file.Parse (text.c_str (), text.size ());
	if (file.HasParseError () || !file.IsObject () || JsonStr (file, "format") != "nordlabai-license-1") {
		lic.error = "not a NordLabAI license file";
		return lic;
	}
	std::string payload, signature;
	if (!B64UrlDecode (JsonStr (file, "payload"), &payload) || !B64UrlDecode (JsonStr (file, "sig"), &signature) ||
		!VerifySignature (payload, signature)) {
		lic.error = "the license signature is not valid";
		return lic;
	}

	rapidjson::Document p;
	p.Parse (payload.c_str (), payload.size ());
	if (p.HasParseError () || !p.IsObject () || JsonStr (p, "product") != "NordLabAI") {
		lic.error = "the license is not for NordLabAI";
		return lic;
	}
	lic.type = JsonStr (p, "type");
	lic.edition = JsonStr (p, "edition");
	lic.key = JsonStr (p, "key");
	lic.email = JsonStr (p, "email");
	lic.seats = (p.HasMember ("seats") && p["seats"].IsInt ()) ? p["seats"].GetInt () : 0;
	lic.major = (p.HasMember ("major") && p["major"].IsInt ()) ? p["major"].GetInt () : 0;
	lic.expires = ParseIso (JsonStr (p, "expires"));

	if (lic.type != "license" && lic.type != "trial") {
		lic.error = "unknown license type";
		return lic;
	}
	if (lic.major < kMajor) {
		lic.error = "the license is for NordLabAI " + std::to_string (lic.major) + ".x";
		return lic;
	}

	int hits = 0;
	if (p.HasMember ("fp") && p["fp"].IsArray () && p["fp"].Size () == 3) {
		const Machine& m = ThisMachine ();
		for (rapidjson::SizeType i = 0; i < 3; ++i)
			if (p["fp"][i].IsString () && m.fp[i] == p["fp"][i].GetString ())
				++hits;
	}
	if (hits < 2) {
		lic.error = "the license belongs to another computer";
		return lic;
	}
	lic.valid = true;
	return lic;
}

// The "license" object of a server answer, as text for the file.
std::string	LicenseObjectText (const rapidjson::Document& answer)
{
	if (!answer.IsObject () || !answer.HasMember ("license") || !answer["license"].IsObject ())
		return std::string ();
	rapidjson::StringBuffer				buffer;
	rapidjson::Writer<rapidjson::StringBuffer>	writer (buffer);
	answer["license"].Accept (writer);
	return std::string (buffer.GetString (), buffer.GetSize ());
}

// --- state ------------------------------------------------------------------------
// license-state.json: {"localTrialStart":..,"lastSeen":..,"lastValidate":..,
//                      "pendingTried":"NLAI-..","lastError":".."}

struct State {
	long long	localTrialStart = 0;
	long long	lastSeen = 0;
	long long	lastValidate = 0;
	std::string	pendingTried;
	std::string	lastError;
};

State	LoadState ()
{
	const std::string text = ReadFile (StatePath ());
	State s;
	s.localTrialStart = GetJsonInt64 (text, "localTrialStart", 0);
	s.lastSeen = GetJsonInt64 (text, "lastSeen", 0);
	s.lastValidate = GetJsonInt64 (text, "lastValidate", 0);
	s.pendingTried = GetJsonString (text, "pendingTried", "");
	s.lastError = GetJsonString (text, "lastError", "");
	const long long reg = RegTrialStart ();
	if (reg > 0 && (s.localTrialStart == 0 || reg < s.localTrialStart))
		s.localTrialStart = reg;		// the earlier record wins
	return s;
}

void	SaveState (const State& s)
{
	const std::string text = "{\"localTrialStart\":" + std::to_string (s.localTrialStart) +
							 ",\"lastSeen\":" + std::to_string (s.lastSeen) +
							 ",\"lastValidate\":" + std::to_string (s.lastValidate) +
							 ",\"pendingTried\":\"" + JsonEscape (s.pendingTried) + "\"" +
							 ",\"lastError\":\"" + JsonEscape (s.lastError) + "\"}";
	WriteFile (StatePath (), text);
	if (s.localTrialStart > 0)
		RegSetTrialStart (s.localTrialStart);
}

// --- cache ------------------------------------------------------------------------

std::mutex	cacheMutex;
bool		cacheLoaded = false;
License		cacheLicense;
bool		cacheFileExists = false;
State		cacheState;

void	ReloadLocked ()
{
	const std::string text = ReadFile (LicensePath ());
	cacheFileExists = !text.empty ();
	cacheLicense = cacheFileExists ? ParseLicense (text) : License ();
	cacheState = LoadState ();
	const long long now = Now ();
	if (now > cacheState.lastSeen) {
		cacheState.lastSeen = now;
		SaveState (cacheState);
	}
	cacheLoaded = true;
}

void	EnsureLoadedLocked ()
{
	if (!cacheLoaded)
		ReloadLocked ();
}

bool	ClockTurnedBackLocked ()
{
	return Now () + kClockSlack < cacheState.lastSeen;
}

bool	HasPaidLicenseLocked ()
{
	return cacheLicense.valid && cacheLicense.type == "license";
}

// Seconds of trial left (signed trial first, local trial otherwise); <= 0 when over.
long long	TrialLeftLocked (bool* local)
{
	*local = false;
	if (ClockTurnedBackLocked ())
		return 0;
	if (cacheLicense.valid && cacheLicense.type == "trial")
		return cacheLicense.expires - Now ();
	if (cacheState.localTrialStart > 0) {
		*local = true;
		return cacheState.localTrialStart + kTrialSeconds - Now ();
	}
	return 0;
}

bool	AllowsLocked ()
{
	EnsureLoadedLocked ();
	if (HasPaidLicenseLocked ())
		return true;
	bool local = false;
	return TrialLeftLocked (&local) > 0;
}

void	Reload ()
{
	std::lock_guard<std::mutex> lock (cacheMutex);
	ReloadLocked ();
}

void	SetLicenseError (const std::string& message)
{
	std::lock_guard<std::mutex> lock (cacheMutex);
	EnsureLoadedLocked ();
	cacheState.lastError = message;
	SaveState (cacheState);
}

std::string	ServerUrl ()
{
	std::string url = GetJsonString (LoadSettings (), "licenseServer", NORDLAB_LICENSE_SERVER);
	while (!url.empty () && url.back () == '/')
		url.pop_back ();
	return url;
}

std::string	BuyUrl ()
{
	return GetJsonString (LoadSettings (), "licenseBuyUrl", NORDLAB_BUY_URL);
}

std::string	MaskKey (const std::string& key)
{
	return key.size () == 24 ? key.substr (0, 5) + "****-****-****-" + key.substr (20) : key;
}

std::string	NormalizeKey (const std::string& input)
{
	static const std::string alphabet = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
	std::string s;
	for (char c : input) {
		if (c == ' ' || c == '-' || c == '_' || c == '\t' || c == '\r' || c == '\n')
			continue;
		s += (char) std::toupper ((unsigned char) c);
	}
	if (s.rfind ("NLAI", 0) == 0)
		s = s.substr (4);
	for (char& c : s) {
		if (c == 'O') c = '0';
		if (c == 'I' || c == 'L') c = '1';
	}
	if (s.size () != 16 || s.find_first_not_of (alphabet) != std::string::npos)
		return std::string ();
	return "NLAI-" + s.substr (0, 4) + "-" + s.substr (4, 4) + "-" + s.substr (8, 4) + "-" + s.substr (12, 4);
}

// --- talking to the server -----------------------------------------------------------

struct Answer {
	bool				reached = false;	// an HTTP answer with a JSON body came back
	bool				ok = false;
	std::string			body;
	rapidjson::Document	json;
	std::string			error;				// network error text when not reached
};

void	Call (const std::string& path, const std::string& body, Answer* answer)
{
	const std::string url = ServerUrl ();
	if (url.empty ()) {
		answer->error = "no license server";
		return;
	}
	const HttpResult r = PostJson (url + path, std::string (), body, kHttpTimeoutMs);
	answer->body = r.body;
	answer->json.Parse (r.body.c_str (), r.body.size ());
	answer->reached = r.status > 0 && !answer->json.HasParseError () && answer->json.IsObject ();
	answer->ok = answer->reached && r.ok && answer->json.HasMember ("ok") && answer->json["ok"].IsBool () && answer->json["ok"].GetBool ();
	if (!answer->reached)
		answer->error = r.error.empty () ? "the license server did not answer" : r.error;
}

std::string	MachineBody (const std::string& key)
{
	std::string body = "{";
	if (!key.empty ())
		body += "\"key\":\"" + JsonEscape (key) + "\",";
	body += "\"fp\":" + FingerprintJson () + ",\"machine\":\"" + JsonEscape (ThisMachine ().name) + "\"}";
	return body;
}

std::string	Failure (const std::string& error, const std::string& message, const std::string& extra = std::string ())
{
	return "{\"ok\":false,\"error\":\"" + JsonEscape (error) + "\",\"message\":\"" + JsonEscape (message) + "\"" + extra + "}";
}

// A failed server answer goes to the page as it is (error code, message, machines...).
std::string	ServerFailure (const Answer& a)
{
	if (a.reached)
		return a.body;
	return Failure ("network", a.error);
}

std::string	Success ()
{
	return "{\"ok\":true,\"status\":" + LicenseStatusJson () + "}";
}

// Checks the answer's license against our key and this machine before it replaces anything.
std::string	SaveAnswerLicense (const Answer& a)
{
	const std::string text = LicenseObjectText (a.json);
	const License lic = ParseLicense (text);
	if (!lic.valid)
		return Failure ("bad_license", lic.error.empty () ? "the server sent no license" : lic.error);
	if (!WriteFile (LicensePath (), text))
		return Failure ("write", "cannot write " + LicensePath ().string ());
	Reload ();
	SetLicenseError (std::string ());
	return Success ();
}

std::string	DoActivate (const std::string& rawKey)
{
	const std::string key = NormalizeKey (rawKey);
	if (key.empty ())
		return Failure ("bad_key", "This is not a NordLabAI license key (NLAI-XXXX-XXXX-XXXX-XXXX).");
	Answer a;
	Call ("/v1/activate", MachineBody (key), &a);
	if (!a.ok)
		return ServerFailure (a);
	return SaveAnswerLicense (a);
}

std::string	DoDeactivate ()
{
	std::string key;
	{
		std::lock_guard<std::mutex> lock (cacheMutex);
		EnsureLoadedLocked ();
		if (HasPaidLicenseLocked ())
			key = cacheLicense.key;
	}
	if (key.empty ())
		return Failure ("no_license", "This computer has no activated license.");
	Answer a;
	Call ("/v1/deactivate", MachineBody (key), &a);
	if (!a.ok)
		return ServerFailure (a);
	std::error_code ec;
	fs::remove (LicensePath (), ec);
	Reload ();
	return Success ();
}

std::string	DoTrial ()
{
	{
		std::lock_guard<std::mutex> lock (cacheMutex);
		EnsureLoadedLocked ();
		if (HasPaidLicenseLocked ())
			return Success ();
	}
	Answer a;
	Call ("/v1/trial", MachineBody (std::string ()), &a);
	if (a.ok)
		return SaveAnswerLicense (a);

	// No server (not configured, offline, firewall): the trial runs locally, once.
	{
		std::lock_guard<std::mutex> lock (cacheMutex);
		EnsureLoadedLocked ();
		if (cacheState.localTrialStart == 0) {
			cacheState.localTrialStart = Now ();
			SaveState (cacheState);
		}
	}
	nordlab::Log ("license: local trial (" + (a.reached ? a.body.substr (0, 200) : a.error) + ")");
	return Success ();
}

std::string	DoValidate ()
{
	std::string key;
	{
		std::lock_guard<std::mutex> lock (cacheMutex);
		EnsureLoadedLocked ();
		if (HasPaidLicenseLocked ())
			key = cacheLicense.key;
	}
	if (key.empty ())
		return Success ();
	Answer a;
	Call ("/v1/validate", MachineBody (key), &a);
	if (!a.ok)
		return ServerFailure (a);		// offline: nothing changes

	const std::string status = JsonStr (a.json, "status");
	{
		std::lock_guard<std::mutex> lock (cacheMutex);
		cacheState.lastValidate = Now ();
		SaveState (cacheState);
	}
	if (status == "revoked" || status == "released") {
		std::error_code ec;
		fs::remove (LicensePath (), ec);
		Reload ();
		SetLicenseError (status == "revoked" ? "revoked" : "released");
	}
	return Success ();
}

std::string	RunAction (const std::string& payload)
{
	const std::string action = GetJsonString (payload, "action", "");
	if (action == "activate")	return DoActivate (GetJsonString (payload, "key", ""));
	if (action == "deactivate")	return DoDeactivate ();
	if (action == "trial")		return DoTrial ();
	if (action == "validate")	return DoValidate ();
	return Failure ("bad_request", "unknown action " + action);
}

std::mutex							resultMutex;
std::map<std::string, std::string>	results;

} // namespace

// =====================================================================================

void	LicenseStartup ()
{
	std::wstring	pendingWide = RegString (HKEY_LOCAL_MACHINE, L"LicenseKey");
	const std::string pending = NormalizeKey (FromWide (pendingWide.c_str (), (int) pendingWide.size ()));

	bool needTrial = false, needPending = false, needValidate = false;
	{
		std::lock_guard<std::mutex> lock (cacheMutex);
		ReloadLocked ();
		const bool paid = HasPaidLicenseLocked ();
		needPending = !paid && !pending.empty () && cacheState.pendingTried != pending;
		needTrial = !paid && !needPending && !(cacheLicense.valid && cacheLicense.type == "trial") &&
					cacheState.localTrialStart == 0;
		needValidate = paid && Now () - cacheState.lastValidate > kValidateSeconds;
		if (needPending) {
			cacheState.pendingTried = pending;
			SaveState (cacheState);
		}
	}
	nordlab::Log (std::string ("license: start allows=") + (LicenseAllowsUse () ? "1" : "0") +
				  " key=" NORDLAB_LICENSE_KEY_ID " server=" + (ServerUrl ().empty () ? "none" : ServerUrl ()));

	if (!needTrial && !needPending && !needValidate)
		return;

	std::thread ([needTrial, needPending, needValidate, pending] () {
		if (needPending) {
			const std::string r = DoActivate (pending);
			nordlab::Log ("license: installer key -> " + r.substr (0, 200));
			if (r.find ("\"ok\":true") == std::string::npos) {
				SetLicenseError (GetJsonString (r, "message", "activation failed"));
				DoTrial ();
			}
		}
		if (needTrial)
			DoTrial ();
		if (needValidate)
			DoValidate ();
	}).detach ();
}

bool	LicenseAllowsUse ()
{
	std::lock_guard<std::mutex> lock (cacheMutex);
	return AllowsLocked ();
}

std::string	LicenseRefusalText ()
{
	switch (LanguageIndex ()) {
		case 1:	 return "Die NordLabAI-Testphase ist abgelaufen oder die Lizenz ist nicht aktiviert. Öffnen Sie NordLab AI > Einstellungen > Lizenz.";
		case 2:	 return "El periodo de prueba de NordLabAI ha terminado o la licencia no está activada. Abra NordLab AI > Ajustes > Licencia.";
		case 3:	 return "Пробный период NordLabAI закончился или лицензия не активирована. Откройте NordLab AI > Настройки > Лицензия.";
		default: return "The NordLabAI trial has ended or the license is not activated. Open NordLab AI > Settings > License.";
	}
}

std::string	LicenseStatusJson ()
{
	std::lock_guard<std::mutex> lock (cacheMutex);
	EnsureLoadedLocked ();

	std::string	state;
	long long	expires = 0;
	bool		local = false;
	if (HasPaidLicenseLocked ()) {
		state = "licensed";
	} else {
		const long long left = TrialLeftLocked (&local);
		const bool hadTrial = (cacheLicense.valid && cacheLicense.type == "trial") || cacheState.localTrialStart > 0;
		if (hadTrial) {
			expires = Now () + left;
			if (cacheLicense.valid && cacheLicense.type == "trial")
				expires = cacheLicense.expires;
			else if (local)
				expires = cacheState.localTrialStart + kTrialSeconds;
		}
		state = left > 0 ? "trial" : (hadTrial ? "trialExpired" : "none");
	}
	const long long daysLeft = (state == "trial") ? (expires - Now () + 86399) / 86400 : 0;

	std::string out = "{\"state\":\"" + state + "\"";
	if (state == "licensed") {
		out += ",\"edition\":\"" + JsonEscape (cacheLicense.edition) + "\"";
		out += ",\"seats\":" + std::to_string (cacheLicense.seats);
		out += ",\"key\":\"" + JsonEscape (MaskKey (cacheLicense.key)) + "\"";
		out += ",\"email\":\"" + JsonEscape (cacheLicense.email) + "\"";
	}
	if (expires > 0)
		out += ",\"expires\":\"" + FormatIso (expires) + "\"";
	out += ",\"daysLeft\":" + std::to_string (daysLeft);
	out += std::string (",\"localTrial\":") + (local ? "true" : "false");
	out += std::string (",\"clockBack\":") + (ClockTurnedBackLocked () ? "true" : "false");
	out += std::string (",\"serverConfigured\":") + (ServerUrl ().empty () ? "false" : "true");
	out += ",\"machine\":\"" + JsonEscape (ThisMachine ().name) + "\"";
	std::string fileError = (cacheFileExists && !cacheLicense.valid) ? cacheLicense.error : std::string ();
	out += ",\"fileError\":\"" + JsonEscape (fileError) + "\"";
	out += ",\"lastError\":\"" + JsonEscape (cacheState.lastError) + "\"";
	out += ",\"buyUrl\":\"" + JsonEscape (BuyUrl ()) + "\"";
	out += ",\"keyId\":\"" NORDLAB_LICENSE_KEY_ID "\"}";
	return out;
}

void	StartLicenseAction (const std::string& requestId, const std::string& payloadJson)
{
	std::thread ([requestId, payloadJson] () {
		const std::string result = RunAction (payloadJson);
		std::lock_guard<std::mutex> lock (resultMutex);
		results[requestId] = result;
	}).detach ();
}

std::string	PollLicenseAction (const std::string& requestId)
{
	std::lock_guard<std::mutex> lock (resultMutex);
	auto it = results.find (requestId);
	if (it == results.end ())
		return std::string ();
	const std::string out = it->second;
	results.erase (it);
	return out;
}

std::string	LicenseRequestCode (const std::string& rawKey)
{
	const std::string key = NormalizeKey (rawKey);
	if (key.empty ())
		return std::string ();
	return B64UrlEncode (MachineBody (key));
}

std::string	LicenseImport (const std::string& fileText)
{
	std::string text = fileText;
	while (!text.empty () && std::isspace ((unsigned char) text.back ()))
		text.pop_back ();
	const License lic = ParseLicense (text);
	if (!lic.valid)
		return Failure ("bad_license", lic.error);
	if (!WriteFile (LicensePath (), text))
		return Failure ("write", "cannot write " + LicensePath ().string ());
	Reload ();
	SetLicenseError (std::string ());
	return Success ();
}

} // namespace nordlab
