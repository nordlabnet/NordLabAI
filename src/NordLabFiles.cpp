// *****************************************************************************
// NordLabAI - one root folder for AI and scenarios (implementation)
// *****************************************************************************

#include "APIEnvir.h"		// pulls in <windows.h> through Win32Interface.hpp
#include "NordLabFiles.hpp"
#include "NordLabDocs.hpp"	// CheckDocument: the attachment allowlist and size limits
#include "NordLabSettings.hpp"
#include "NordLabSecrets.hpp"
#include "NordLabHttp.hpp"	// ToWide / FromWide

#include <shellapi.h>
#include <commdlg.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

#pragma comment (lib, "shell32.lib")
#pragma comment (lib, "comdlg32.lib")

namespace fs = std::filesystem;

namespace nordlab {

namespace {

// --- Path helpers ------------------------------------------------------------

fs::path	PathFromUtf8 (const std::string& s)
{
	return fs::path (ToWide (s));
}

std::string	Utf8FromPath (const fs::path& p)
{
	const std::wstring w = p.wstring ();
	return FromWide (w.c_str (), (int) w.size ());
}

bool	StartsWithPath (const fs::path& base, const fs::path& p)
{
	const std::wstring	b = base.wstring ();
	const std::wstring	q = p.wstring ();

	if (b.empty () || q.size () < b.size ())
		return false;
	if (::_wcsnicmp (q.c_str (), b.c_str (), b.size ()) != 0)
		return false;
	if (q.size () == b.size ())
		return true;
	return q[b.size ()] == L'\\' || q[b.size ()] == L'/';
}

bool	ValidateRelative (const std::string& rel, std::string* error)
{
	if (rel.find ('\0') != std::string::npos) {
		*error = "path contains a NUL character";
		return false;
	}
	if (rel.empty ())
		return true;
	if (rel[0] == '\\' || rel[0] == '/') {
		*error = "absolute paths are not allowed";
		return false;
	}

	const fs::path p = PathFromUtf8 (rel);
	if (p.is_absolute () || p.has_root_name () || p.has_root_directory ()) {
		*error = "absolute paths are not allowed";
		return false;
	}

	for (const auto& part : p) {
		const std::wstring s = part.wstring ();
		if (s == L"..") {
			*error = "parent path segments are not allowed";
			return false;
		}
		if (s.find (L':') != std::wstring::npos) {
			*error = "drive letters are not allowed";
			return false;
		}
	}
	return true;
}

fs::path	CanonicalRoot (std::error_code* ecOut = nullptr)
{
	const fs::path	root = PathFromUtf8 (RootDir ());
	std::error_code	ec;
	fs::create_directories (root, ec);

	fs::path canon = fs::weakly_canonical (root, ec);
	if (ec) {
		ec.clear ();
		canon = fs::absolute (root, ec);
	}
	if (ecOut != nullptr)
		*ecOut = ec;
	return canon;
}

// Resolves a root-relative path and proves it still lies inside the root.
bool	Resolve (const std::string& rel, fs::path* out, std::string* error)
{
	if (!ValidateRelative (rel, error))
		return false;

	std::error_code	ec;
	const fs::path	root = CanonicalRoot (&ec);
	if (ec || !fs::is_directory (root, ec)) {
		*error = "root folder is not available";
		return false;
	}

	const fs::path	target = rel.empty () ? root : (root / PathFromUtf8 (rel));
	fs::path		canon = fs::weakly_canonical (target, ec);
	if (ec) {
		ec.clear ();
		canon = target.lexically_normal ();
	}

	if (!StartsWithPath (root, canon)) {
		*error = "path is outside the NordLabAI root";
		return false;
	}

	*out = canon;
	return true;
}

enum class Zone { Root, In, Out, Tmp, Scenarios, Trash, Other };

Zone	ZoneOf (const fs::path& root, const fs::path& p)
{
	if (StartsWithPath (root / "data" / "in", p))		return Zone::In;
	if (StartsWithPath (root / "data" / "out", p))		return Zone::Out;
	if (StartsWithPath (root / "data" / "tmp", p))		return Zone::Tmp;
	if (StartsWithPath (root / "scenarios", p))			return Zone::Scenarios;
	if (StartsWithPath (root / "trash", p))				return Zone::Trash;
	if (StartsWithPath (root, p))						return Zone::Root;
	return Zone::Other;
}

// --- Small utilities ---------------------------------------------------------

std::string	ErrorJson (const std::string& error)
{
	return "{\"ok\":false,\"error\":\"" + JsonEscape (error) + "\"}";
}

std::string	OkJson (const std::string& path, const std::string& extra = std::string ())
{
	std::string out = "{\"ok\":true,\"path\":\"" + JsonEscape (path) + "\"";
	if (!extra.empty ())
		out += "," + extra;
	out += "}";
	return out;
}

std::string	NowIso ()
{
	SYSTEMTIME st;
	::GetLocalTime (&st);
	char buf[32];
	std::snprintf (buf, sizeof (buf), "%04d-%02d-%02dT%02d:%02d:%02d",
				   (int) st.wYear, (int) st.wMonth, (int) st.wDay,
				   (int) st.wHour, (int) st.wMinute, (int) st.wSecond);
	return buf;
}

std::string	Today ()
{
	SYSTEMTIME st;
	::GetLocalTime (&st);
	char buf[16];
	std::snprintf (buf, sizeof (buf), "%04d-%02d-%02d", (int) st.wYear, (int) st.wMonth, (int) st.wDay);
	return buf;
}

bool	WriteFileText (const fs::path& p, const std::string& text)
{
	std::error_code ec;
	fs::create_directories (p.parent_path (), ec);

	std::ofstream out (p, std::ios::binary | std::ios::trunc);
	if (!out)
		return false;
	out.write (text.data (), (std::streamsize) text.size ());
	return out.good ();
}

bool	ReadFileText (const fs::path& p, std::string* text)
{
	std::ifstream in (p, std::ios::binary);
	if (!in)
		return false;
	std::ostringstream ss;
	ss << in.rdbuf ();
	*text = ss.str ();
	return true;
}

std::string	Trim (const std::string& s)
{
	size_t begin = 0;
	size_t end = s.size ();

	// UTF-8 BOM
	if (end >= 3 && (unsigned char) s[0] == 0xEF && (unsigned char) s[1] == 0xBB && (unsigned char) s[2] == 0xBF)
		begin = 3;

	while (begin < end && std::isspace ((unsigned char) s[begin]))
		++begin;
	while (end > begin && std::isspace ((unsigned char) s[end - 1]))
		--end;
	return s.substr (begin, end - begin);
}

std::string	LowerAscii (const std::string& s)
{
	std::string out = s;
	for (char& c : out)
		c = (char) std::tolower ((unsigned char) c);
	return out;
}

void	Audit (const std::string& op, const std::string& path, const std::string& detail)
{
	std::error_code		ec;
	const fs::path		tmp = PathFromUtf8 (RootDir ()) / "data" / "tmp";
	fs::create_directories (tmp, ec);

	std::ofstream out (tmp / "audit.jsonl", std::ios::binary | std::ios::app);
	if (!out)
		return;
	out << "{\"ts\":\"" << NowIso () << "\",\"op\":\"" << JsonEscape (op)
			   << "\",\"path\":\"" << JsonEscape (path) << "\"";
	if (!detail.empty ())
		out << ",\"detail\":\"" << JsonEscape (detail) << "\"";
	out << "}\n";
}

} // namespace

// --- Public API --------------------------------------------------------------

std::string	EnsureRoot ()
{
	const fs::path	root = PathFromUtf8 (RootDir ());
	std::error_code	ec;
	fs::create_directories (root, ec);
	const bool	rootOk = fs::is_directory (root, ec);

	const char*	const subs[] = { "scenarios", "data", "data/in", "data/out", "data/tmp", "trash" };
	bool			folderOk[6] = { false, false, false, false, false, false };
	std::string		error;

	for (int i = 0; i < 6; ++i) {
		ec.clear ();
		fs::create_directories (root / subs[i], ec);
		folderOk[i] = fs::is_directory (root / subs[i], ec);
		if (!folderOk[i] && error.empty ())
			error = std::string ("cannot create ") + subs[i];
	}

	bool writable = false;
	if (rootOk) {
		const fs::path probe = root / "data" / "tmp" / ".nordlab-write-test";
		std::ofstream out (probe, std::ios::binary | std::ios::trunc);
		if (out) {
			out << "ok";
			out.close ();
			ec.clear ();
			fs::remove (probe, ec);
			writable = true;
		}
	}

	if (!rootOk && error.empty ())
		error = "cannot create the root folder";
	if (rootOk && !writable && error.empty ())
		error = "root folder is not writable";

	std::string out = "{\"ok\":";
	out += (rootOk && writable && error.empty ()) ? "true" : "false";
	out += ",\"root\":\"" + JsonEscape (Utf8FromPath (root)) + "\"";
	out += ",\"serviceDir\":\"" + JsonEscape (DataDir ()) + "\"";
	out += ",\"writable\":";
	out += writable ? "true" : "false";
	out += ",\"folders\":{";
	out += "\"scenarios\":";	out += folderOk[0] ? "true" : "false";
	out += ",\"in\":";			out += folderOk[2] ? "true" : "false";
	out += ",\"out\":";		out += folderOk[3] ? "true" : "false";
	out += ",\"tmp\":";		out += folderOk[4] ? "true" : "false";
	out += ",\"trash\":";		out += folderOk[5] ? "true" : "false";
	out += "}";
	if (!error.empty ())
		out += ",\"error\":\"" + JsonEscape (error) + "\"";
	out += "}";
	return out;
}

std::string	ListDir (const std::string& relPath)
{	fs::path	p;
	std::string	error;
	if (!Resolve (relPath, &p, &error))
		return ErrorJson (error);

	std::error_code ec;
	if (!fs::is_directory (p, ec))
		return ErrorJson ("not a directory");

	struct Entry {
		std::string	name;
		bool		dir;
		long long	size;
		std::string	ext;
	};

	std::vector<Entry>	entries;
	for (const auto& e : fs::directory_iterator (p, ec)) {
		if (ec)
			break;

		Entry entry;
		entry.name = Utf8FromPath (e.path ().filename ());
		if (entry.name.empty ())
			continue;

		entry.dir = e.is_directory (ec);
		ec.clear ();
		entry.size = 0;
		if (!entry.dir && e.is_regular_file (ec)) {
			const auto size = fs::file_size (e.path (), ec);
			if (!ec)
				entry.size = (long long) size;
			ec.clear ();
		}
		entry.ext = LowerAscii (Utf8FromPath (e.path ().extension ()));

		entries.push_back (entry);
		if (entries.size () >= 1000)
			break;
	}

	std::sort (entries.begin (), entries.end (), [] (const Entry& a, const Entry& b) {
		if (a.dir != b.dir)
			return a.dir;
		return _stricmp (a.name.c_str (), b.name.c_str ()) < 0;
	});

	std::string out = "{\"path\":\"" + JsonEscape (Utf8FromPath (p)) + "\",\"entries\":[";
	for (size_t i = 0; i < entries.size (); ++i) {
		if (i > 0)
			out += ",";
		out += "{\"name\":\"" + JsonEscape (entries[i].name) + "\"";
		out += ",\"dir\":";
		out += entries[i].dir ? "true" : "false";
		out += ",\"size\":" + std::to_string (entries[i].size);
		out += ",\"ext\":\"" + JsonEscape (entries[i].ext) + "\"}";
	}
	out += "]}";
	return out;
}

bool	ResolveReadPath (const std::string& relPath, std::string* absolutePath, std::string* error)
{
	fs::path p;
	if (!Resolve (relPath, &p, error))
		return false;
	*absolutePath = Utf8FromPath (p);
	return true;
}

void	AuditEvent (const std::string& op, const std::string& path, const std::string& detail)
{
	Audit (op, path, detail);
}

std::string	MakeDir (const std::string& relPath)
{
	fs::path	p;
	std::string	error;
	if (!Resolve (relPath, &p, &error))
		return ErrorJson (error);

	const fs::path	root = CanonicalRoot ();
	const Zone		zone = ZoneOf (root, p);
	if (zone != Zone::Out && zone != Zone::Tmp && zone != Zone::Scenarios)
		return ErrorJson ("mkdir is allowed only in scenarios/, data/out/ and data/tmp/");

	std::error_code ec;
	fs::create_directories (p, ec);
	if (ec || !fs::is_directory (p, ec))
		return ErrorJson ("cannot create folder");

	Audit ("mkdir", relPath, "");
	return OkJson (Utf8FromPath (p));
}

std::string	TrashEntry (const std::string& relPath)
{
	fs::path	p;
	std::string	error;
	if (!Resolve (relPath, &p, &error))
		return ErrorJson (error);

	const fs::path	root = CanonicalRoot ();
	if (p == root)
		return ErrorJson ("the root folder itself cannot be moved to trash");

	std::error_code ec;
	if (!fs::exists (p, ec))
		return ErrorJson ("path not found");

	const fs::path	base = root / "trash" / Today () / p.lexically_relative (root);
	fs::path		target = base;
	for (int i = 1; fs::exists (target, ec) && i < 1000; ++i)
		target = fs::path (base.wstring () + L"." + std::to_wstring (i));

	fs::create_directories (target.parent_path (), ec);
	if (ec)
		return ErrorJson ("cannot create trash folder");

	fs::rename (p, target, ec);
	if (ec) {
		// Different volume or a locked file: copy, then remove the original.
		ec.clear ();
		fs::copy (p, target, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
		if (!ec) {
			fs::remove_all (p, ec);
		}
	}
	if (ec)
		return ErrorJson ("cannot move to trash");

	Audit ("trash", relPath, "to=" + Utf8FromPath (target));
	return OkJson (Utf8FromPath (target));
}

std::string	WriteCsv (const std::string& payloadJson)
{
	const std::string path = GetJsonString (payloadJson, "path", "");
	const std::string csv = GetJsonString (payloadJson, "csv", "");

	if (path.empty ())
		return ErrorJson ("missing path");
	if (csv.empty ())
		return ErrorJson ("missing csv");

	fs::path	p;
	std::string	error;
	if (!Resolve (path, &p, &error))
		return ErrorJson (error);

	const fs::path	root = CanonicalRoot ();
	const Zone		zone = ZoneOf (root, p);
	if (zone != Zone::Out && zone != Zone::Tmp)
		return ErrorJson ("CSV may be written only into data/out/ or data/tmp/");

	if (LowerAscii (Utf8FromPath (p.extension ())) != ".csv")
		return ErrorJson ("only .csv files are allowed");

	std::string content = csv;
	if (GetJsonBool (LoadSettings (), "csvBom", true) &&
		(content.size () < 3 || content.compare (0, 3, "\xEF\xBB\xBF") != 0)) {
		content = "\xEF\xBB\xBF" + content;
	}

	if (!WriteFileText (p, content))
		return ErrorJson ("cannot write file");

	Audit ("csvWrite", path, "bytes=" + std::to_string (content.size ()));
	return OkJson (Utf8FromPath (p), "\"bytes\":" + std::to_string (content.size ()));
}

std::string	OpenFolder (const std::string& which)
{
	const fs::path	root = CanonicalRoot ();
	fs::path		target = root;

	if (which == "in")				target = root / "data" / "in";
	else if (which == "out")		target = root / "data" / "out";
	else if (which == "tmp")		target = root / "data" / "tmp";
	else if (which == "scenarios")	target = root / "scenarios";
	else if (which == "trash")		target = root / "trash";

	std::error_code ec;
	fs::create_directories (target, ec);
	if (!fs::is_directory (target, ec))
		return ErrorJson ("folder is not available");

	const std::wstring	w = target.wstring ();
	const HINSTANCE		result = ::ShellExecuteW (nullptr, L"open", w.c_str (), nullptr, nullptr, SW_SHOWNORMAL);
	if ((INT_PTR) result <= 32)
		return ErrorJson ("cannot open folder");

	return "ok";
}

// --- Settings import/export --------------------------------------------------

namespace {

bool	ChooseFile (bool save, std::wstring* out)
{
	wchar_t	file[32768] = { 0 };

	OPENFILENAMEW ofn;
	::ZeroMemory (&ofn, sizeof (ofn));
	ofn.lStructSize = sizeof (ofn);
	ofn.hwndOwner = ::GetActiveWindow ();
	ofn.lpstrFilter = L"NordLabAI settings (*.json)\0*.json\0All files\0*.*\0\0";
	ofn.lpstrFile = file;
	ofn.nMaxFile = _countof (file);
	ofn.lpstrDefExt = L"json";

	if (save) {
		ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
		ofn.lpstrTitle = L"Export NordLabAI settings";
		if (!::GetSaveFileNameW (&ofn))
			return false;
	} else {
		ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
		ofn.lpstrTitle = L"Import NordLabAI settings";
		if (!::GetOpenFileNameW (&ofn))
			return false;
	}

	*out = file;
	return true;
}

fs::path	SettingsFile ()
{
	return fs::path (DataDir ()) / "settings.json";
}

} // namespace

std::string	ExportSettings ()
{
	std::wstring file;
	if (!ChooseFile (true, &file))
		return "cancelled";

	const std::string text = LoadSettings ();
	if (!WriteFileText (fs::path (file), text.empty () ? "{}" : text))
		return "cannot write file";

	Audit ("settingsExport", "settings.json", "external");
	return "ok";
}

std::string	ImportSettings ()
{
	std::wstring file;
	if (!ChooseFile (false, &file))
		return "cancelled";

	std::string text;
	if (!ReadFileText (fs::path (file), &text))
		return "cannot read file";

	text = Trim (text);
	if (text.size () < 2 || text.front () != '{' || text.back () != '}')
		return "not a settings JSON object";

	// Keep the previous settings next to the service folder as a fallback.
	std::error_code ec;
	const fs::path	settingsFile = SettingsFile ();
	if (fs::exists (settingsFile, ec)) {
		ec.clear ();
		fs::copy_file (settingsFile, fs::path (DataDir ()) / "settings.backup.json",
					   fs::copy_options::overwrite_existing, ec);
	}

	// Through SaveSettings, so keys in a file exported by an older version go to the
	// Windows Credential Manager instead of settings.json.
	const std::string saved = SaveSettings (text);
	if (saved != "ok")
		return saved;
	MigrateStoredSecrets ();

	Audit ("settingsImport", "settings.json", "external");
	return "ok";
}

// --- Dialog attachments ------------------------------------------------------

namespace {

// The picker offers exactly what the document reader accepts; anything else is
// refused before a byte is copied or uploaded.
const wchar_t	kAttachmentFilter[] =
	L"Documents and images\0"
	L"*.pdf;*.docx;*.pptx;*.xlsx;*.xls;*.csv;*.txt;*.md;*.json;*.png;*.jpg;*.jpeg;*.webp;*.gif;*.bmp;*.tif;*.tiff\0"
	L"All files\0*.*\0\0";

std::string	SafeBucket (const std::string& value)
{
	std::string out;
	for (const char c : value) {
		const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
						(c >= '0' && c <= '9') || c == '-' || c == '_';
		out.push_back (ok ? c : '_');
	}
	if (out.size () > 40)
		out.resize (40);
	return out.empty () ? std::string ("inbox") : out;
}

std::string	SafeFileName (const std::string& name)
{
	std::string out;
	for (const char c : name) {
		const unsigned char u = (unsigned char) c;
		const bool bad = u < 32 || std::strchr ("<>:\"/\\|?*", c) != nullptr;
		out.push_back (bad ? '_' : c);
	}
	while (!out.empty () && (out.back () == ' ' || out.back () == '.'))
		out.pop_back ();
	if (out.size () > 120)
		out.resize (120);
	return out.empty () ? std::string ("file") : out;
}

} // namespace

std::string	PickDocument (const std::string& payloadJson)
{
#if !defined (_WIN32)
	(void) payloadJson;
	return ErrorJson ("attaching files is available on Windows only");
#else
	const std::string	bucket = SafeBucket (GetJsonString (payloadJson, "dialog", ""));
	const std::wstring	title = ToWide (GetJsonString (payloadJson, "title", "Attach a document"));

	wchar_t	file[32768] = { 0 };

	// Start in the working folder's data\in, where the user keeps project inputs.
	// Only lpstrInitialDir: a folder path seeded into lpstrFile makes
	// GetOpenFileNameW fail at once with FNERR_INVALIDFILENAME (seen in 2.0.3).
	// After the first pick Windows may prefer the folder the user chose last.
	std::wstring	startDir;
	{
		std::error_code	ec;
		const fs::path	inDir = CanonicalRoot () / "data" / "in";
		fs::create_directories (inDir, ec);
		if (fs::is_directory (inDir, ec))
			startDir = inDir.wstring ();
	}

	OPENFILENAMEW ofn;
	::ZeroMemory (&ofn, sizeof (ofn));
	ofn.lStructSize = sizeof (ofn);
	ofn.hwndOwner = ::GetActiveWindow ();
	ofn.lpstrInitialDir = startDir.empty () ? nullptr : startDir.c_str ();
	ofn.lpstrFilter = kAttachmentFilter;
	ofn.lpstrFile = file;
	ofn.nMaxFile = _countof (file);
	ofn.lpstrTitle = title.c_str ();
	ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;

	if (!::GetOpenFileNameW (&ofn)) {
		// FALSE is also returned when the dialog could not open at all: say so,
		// instead of looking like the user pressed Cancel.
		const DWORD failure = ::CommDlgExtendedError ();
		if (failure != 0)
			return ErrorJson ("the file dialog could not open (error " + std::to_string ((unsigned long) failure) + ")");
		return "{\"ok\":false,\"cancelled\":true}";
	}

	const fs::path		source (file);
	const std::string	sourceUtf8 = Utf8FromPath (source);
	const std::string	problem = CheckDocument (sourceUtf8);
	if (!problem.empty ())
		return ErrorJson (problem);

	const std::string	dirRel = "data/in/attachments/" + bucket;
	const fs::path		dir = CanonicalRoot () / PathFromUtf8 (dirRel);
	std::error_code		ec;
	fs::create_directories (dir, ec);
	if (ec)
		return ErrorJson ("cannot create " + dirRel);

	std::time_t	now = std::time (nullptr);
	std::tm		tmNow = {};
	localtime_s (&tmNow, &now);
	char stamp[32] = { 0 };
	std::strftime (stamp, sizeof (stamp), "%Y%m%d-%H%M%S", &tmNow);

	// The timestamp keeps the order and makes a repeated name unique.
	const std::string base = std::string (stamp) + "-" + SafeFileName (Utf8FromPath (source.filename ()));
	fs::path dest = dir / PathFromUtf8 (base);
	for (int i = 2; i < 100 && fs::exists (dest, ec); ++i)
		dest = dir / PathFromUtf8 (base + " (" + std::to_string (i) + ")");

	fs::copy_file (source, dest, fs::copy_options::none, ec);
	if (ec)
		return ErrorJson ("cannot copy the file into " + dirRel);

	const std::string	fileName = Utf8FromPath (dest.filename ());
	const std::string	relPath = dirRel + "/" + fileName;
	const auto			bytes = (long long) fs::file_size (dest, ec);

	std::string ext = Utf8FromPath (dest.extension ());
	for (char& c : ext)
		c = (char) std::tolower ((unsigned char) c);

	AuditEvent ("attach", relPath, sourceUtf8);

	return "{\"ok\":true,\"name\":\"" + JsonEscape (fileName) +
		   "\",\"path\":\"" + JsonEscape (relPath) +
		   "\",\"bytes\":" + std::to_string (bytes < 0 ? 0 : bytes) +
		   ",\"ext\":\"" + JsonEscape (ext) + "\"}";
#endif
}

// --- Self-test ---------------------------------------------------------------

namespace {

struct TestCase {
	std::string	name;
	bool		ok;
	std::string	detail;
};

std::string	SelfTestJson (const std::vector<TestCase>& cases)
{
	int passed = 0;
	int failed = 0;

	std::string out = "{\"ok\":true,\"cases\":[";
	for (size_t i = 0; i < cases.size (); ++i) {
		if (cases[i].ok)
			++passed;
		else
			++failed;
		if (i > 0)
			out += ",";
		out += "{\"name\":\"" + JsonEscape (cases[i].name) + "\",\"ok\":";
		out += cases[i].ok ? "true" : "false";
		out += ",\"detail\":\"" + JsonEscape (cases[i].detail) + "\"}";
	}
	out += "],\"passed\":" + std::to_string (passed);
	out += ",\"failed\":" + std::to_string (failed) + "}";
	return out;
}

} // namespace

std::string	SelfTest ()
{
	std::vector<TestCase> cases;

	auto add = [&cases] (const std::string& name, bool ok, const std::string& detail) {
		cases.push_back ({ name, ok, detail });
	};

	// 1. The root and its folders exist.
	{
		const std::string status = EnsureRoot ();
		add ("root is created", status.find ("\"writable\":true") != std::string::npos, status.substr (0, 160));
	}

	// 2. CSV into data/tmp is written.
	const std::string csvPayload = "{\"path\":\"data/tmp/selftest.csv\",\"csv\":\"a;b\\r\\n1;2\\r\\n\"}";
	const std::string csvResult = WriteCsv (csvPayload);
	add ("csv into data/tmp", csvResult.find ("\"ok\":true") != std::string::npos, csvResult);

	// 3. The listing sees the file.
	const std::string listing = ListDir ("data/tmp");
	add ("listing sees the CSV", listing.find ("selftest.csv") != std::string::npos, listing.substr (0, 200));

	// 4. data/in is read-only.
	const std::string inResult = WriteCsv ("{\"path\":\"data/in/evil.csv\",\"csv\":\"x\"}");
	add ("write into data/in is refused", inResult.find ("\"ok\":true") == std::string::npos, inResult);

	// 5. Parent segments are refused.
	const std::string upResult = WriteCsv ("{\"path\":\"../evil.csv\",\"csv\":\"x\"}");
	add ("parent segments are refused", upResult.find ("\"ok\":true") == std::string::npos, upResult);

	// 6. Absolute paths are refused.
	const std::string absResult = WriteCsv ("{\"path\":\"C:/Windows/Temp/evil.csv\",\"csv\":\"x\"}");
	add ("absolute paths are refused", absResult.find ("\"ok\":true") == std::string::npos, absResult);

	// 7. mkdir in data/in is refused.
	const std::string inDir = MakeDir ("data/in/nested");
	add ("mkdir in data/in is refused", inDir.find ("\"ok\":true") == std::string::npos, inDir);

	// 8. mkdir in data/tmp and trash move work.
	const std::string testDir = MakeDir ("data/tmp/selftest-dir");
	add ("mkdir in data/tmp", testDir.find ("\"ok\":true") != std::string::npos, testDir);

	const std::string trashDir = TrashEntry ("data/tmp/selftest-dir");
	add ("trash move", trashDir.find ("\"ok\":true") != std::string::npos, trashDir);

	// 9. Clean up the CSV through trash as well.
	const std::string trashCsv = TrashEntry ("data/tmp/selftest.csv");
	add ("trash CSV", trashCsv.find ("\"ok\":true") != std::string::npos, trashCsv);

	// 10. The attachment allowlist matches the document reader: pdf passes, exe does not.
	{
		std::error_code	ec;
		const fs::path	tmp = CanonicalRoot () / "data" / "tmp";
		fs::create_directories (tmp, ec);

		const fs::path pdf = tmp / "selftest-attach.pdf";
		{ std::ofstream out (pdf, std::ios::binary); out << "%PDF-1.4\n"; }
		const std::string pdfProblem = CheckDocument (Utf8FromPath (pdf));
		add ("attachment allows a pdf", pdfProblem.empty (), pdfProblem);

		const fs::path exe = tmp / "selftest-attach.exe";
		{ std::ofstream out (exe, std::ios::binary); out << "MZ"; }
		add ("attachment refuses an exe", !CheckDocument (Utf8FromPath (exe)).empty (), "");

		ec.clear ();
		fs::remove (pdf, ec);
		ec.clear ();
		fs::remove (exe, ec);
	}

	Audit ("selfTest", "data/tmp", "run");
	return SelfTestJson (cases);
}

} // namespace nordlab
