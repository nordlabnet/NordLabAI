// *****************************************************************************
// NordLabAI - AI document reading through the DeepSeek APIs (implementation)
// *****************************************************************************

#include "APIEnvir.h"		// pulls in <windows.h> through Win32Interface.hpp
#include "NordLabDocs.hpp"
#include "NordLabFiles.hpp"
#include "NordLabHttp.hpp"
#include "NordLabSettings.hpp"

#include <bcrypt.h>
#include <document.h>		// RapidJSON, shipped in the DevKit

#include <chrono>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#pragma comment (lib, "bcrypt.lib")

namespace fs = std::filesystem;

namespace nordlab {

namespace {

// --- Settings ----------------------------------------------------------------

std::string	BaseUrl (const std::string& settings)
{
	std::string base = GetJsonString (settings, "url", "https://api.deepseek.com");
	while (!base.empty () && (base.back () == '/' || base.back () == ' '))
		base.pop_back ();
	return base.empty () ? std::string ("https://api.deepseek.com") : base;
}

std::string	DocModel (const std::string& settings)
{
	const std::string model = GetJsonString (settings, "docModel", "deepseek-flash");
	return model.empty () ? std::string ("deepseek-flash") : model;
}

int	CacheTtlDays (const std::string& settings)
{
	int days = GetJsonInt (settings, "cacheTtlDays", 7);
	if (days < 1)
		days = 1;
	if (days > 30)
		days = 30;
	return days;
}

// Empty string = allowed; otherwise the reason the feature is unavailable.
std::string	Gate (const std::string& settings)
{
	// "openai-compatible" with the DeepSeek URL is a normal setup: the Files API
	// lives on api.deepseek.com, so the URL decides, not the provider label.
	const std::string provider = GetJsonString (settings, "provider", "deepseek");
	const std::string base = BaseUrl (settings);
	const bool deepseekEndpoint = (provider == "deepseek") || base.find ("deepseek.com") != std::string::npos;
	if (!deepseekEndpoint)
		return "document reading needs a DeepSeek endpoint: choose DeepSeek in Settings -> Provider or set the "
			   "URL to https://api.deepseek.com";
	if (!GetJsonBool (settings, "cloudDocs", false))
		return "cloud documents are disabled. Enable Settings -> Documents -> "
			   "Allow sending documents to the cloud";
	return std::string ();
}

// --- Paths and formats -------------------------------------------------------

fs::path	PathFromUtf8 (const std::string& s)
{
	return fs::path (ToWide (s));
}

std::string	Utf8FromPath (const fs::path& p)
{
	const std::wstring w = p.wstring ();
	return FromWide (w.c_str (), (int) w.size ());
}

std::string	LowerAscii (const std::string& s)
{
	std::string out = s;
	for (char& c : out)
		c = (char) std::tolower ((unsigned char) c);
	return out;
}

std::string	FileName (const std::string& pathUtf8)
{
	return Utf8FromPath (PathFromUtf8 (pathUtf8).filename ());
}

enum class Kind { Pdf, Word, Ppt, Spreadsheet, Text, Image, Ebook, Other };

Kind	KindOf (const std::string& pathUtf8)
{
	const std::string ext = LowerAscii (Utf8FromPath (PathFromUtf8 (pathUtf8).extension ()));

	if (ext == ".pdf")											return Kind::Pdf;
	if (ext == ".doc" || ext == ".docx")						return Kind::Word;
	if (ext == ".ppt" || ext == ".pptx")						return Kind::Ppt;
	if (ext == ".xls" || ext == ".xlsx")						return Kind::Spreadsheet;
	if (ext == ".txt" || ext == ".md" || ext == ".csv" || ext == ".json")	return Kind::Text;
	if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" ||
		ext == ".webp" || ext == ".gif" || ext == ".bmp" ||
		ext == ".tif" || ext == ".tiff")						return Kind::Image;
	if (ext == ".epub" || ext == ".mobi")						return Kind::Ebook;
	return Kind::Other;
}

unsigned long long	MaxBytes (Kind kind)
{
	switch (kind) {
		case Kind::Pdf:
		case Kind::Word:
		case Kind::Ppt:			return 100ull * 1024 * 1024;
		case Kind::Spreadsheet:
		case Kind::Text:
		case Kind::Ebook:		return 32ull * 1024 * 1024;
		case Kind::Image:		return 64ull * 1024 * 1024;
		default:				return 0;
	}
}

bool	PurposeFor (Kind kind, const std::string& requested, std::string* purpose, std::string* error)
{
	const std::string req = requested.empty () ? std::string ("auto") : LowerAscii (requested);

	if (kind == Kind::Pdf || kind == Kind::Word || kind == Kind::Ppt) {
		if (req == "user_data") {
			*error = "PDF/Word/PowerPoint cannot be uploaded as user_data; use auto, text or layout";
			return false;
		}
		if (req == "text")
			*purpose = "text_recognition";
		else
			*purpose = "rich_layout_recognition";
		return true;
	}

	if (kind == Kind::Spreadsheet || kind == Kind::Text || kind == Kind::Ebook || kind == Kind::Image) {
		// These formats are read through user_data (spreadsheets become Markdown,
		// images are given to the model as figures).
		if (req == "text" || req == "layout") {
			*error = "text/layout parsing is only for PDF/Word/PowerPoint; this format uses user_data";
			return false;
		}
		*purpose = "user_data";
		return true;
	}

	*error = "unsupported document format";
	return false;
}

// --- SHA-256 and cache -------------------------------------------------------

std::string	Sha256File (const std::string& pathUtf8, std::string* error)
{
	BCRYPT_ALG_HANDLE	alg = nullptr;
	BCRYPT_HASH_HANDLE	hash = nullptr;
	DWORD				objLen = 0, hashLen = 0, resultLen = 0;

	if (!BCRYPT_SUCCESS (::BCryptOpenAlgorithmProvider (&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0))) {
		*error = "cannot open the SHA-256 provider";
		return std::string ();
	}
	if (!BCRYPT_SUCCESS (::BCryptGetProperty (alg, BCRYPT_OBJECT_LENGTH, (PUCHAR) &objLen,
											  sizeof (objLen), &resultLen, 0)) ||
		!BCRYPT_SUCCESS (::BCryptGetProperty (alg, BCRYPT_HASH_LENGTH, (PUCHAR) &hashLen,
											  sizeof (hashLen), &resultLen, 0))) {
		*error = "cannot query the SHA-256 provider";
		::BCryptCloseAlgorithmProvider (alg, 0);
		return std::string ();
	}

	std::vector<BYTE> object (objLen);
	std::vector<BYTE> digest (hashLen);

	if (!BCRYPT_SUCCESS (::BCryptCreateHash (alg, &hash, object.data (), objLen, nullptr, 0, 0))) {
		*error = "cannot create the hash";
		::BCryptCloseAlgorithmProvider (alg, 0);
		return std::string ();
	}

	std::ifstream in (PathFromUtf8 (pathUtf8), std::ios::binary);
	if (!in) {
		*error = "cannot open the file";
		::BCryptDestroyHash (hash);
		::BCryptCloseAlgorithmProvider (alg, 0);
		return std::string ();
	}

	std::vector<char> buffer (65536);
	while (in) {
		in.read (buffer.data (), (std::streamsize) buffer.size ());
		const std::streamsize read = in.gcount ();
		if (read <= 0)
			break;
		if (!BCRYPT_SUCCESS (::BCryptHashData (hash, (PUCHAR) buffer.data (), (ULONG) read, 0))) {
			*error = "cannot hash the file";
			::BCryptDestroyHash (hash);
			::BCryptCloseAlgorithmProvider (alg, 0);
			return std::string ();
		}
	}

	::BCryptFinishHash (hash, digest.data (), hashLen, 0);
	::BCryptDestroyHash (hash);
	::BCryptCloseAlgorithmProvider (alg, 0);

	static const char* const hex = "0123456789abcdef";
	std::string out;
	out.reserve (hashLen * 2);
	for (const BYTE b : digest) {
		out += hex[b >> 4];
		out += hex[b & 0x0F];
	}
	return out;
}

fs::path	CachePath ()
{
	return PathFromUtf8 (RootDir ()) / "data" / "tmp" / "docs-cache.jsonl";
}

long long	NowEpoch ()
{
	using namespace std::chrono;
	return (long long) duration_cast<seconds> (system_clock::now ().time_since_epoch ()).count ();
}

struct CachedDoc {
	bool		found = false;
	std::string	fileId;
	std::string	filename;
	long long	bytes = 0;
};

CachedDoc	LookupCache (const std::string& sha, const std::string& purpose,
						const std::string& base, int ttlDays)
{
	CachedDoc out;
	std::ifstream in (CachePath (), std::ios::binary);
	if (!in)
		return out;

	const long long now = NowEpoch ();
	std::string line;
	while (std::getline (in, line)) {
		if (line.empty ())
			continue;
		if (GetJsonString (line, "sha256", "") != sha ||
			GetJsonString (line, "purpose", "") != purpose ||
			GetJsonString (line, "base", "") != base) {
			continue;
		}

		const long long uploadedAt = GetJsonInt64 (line, "uploadedAt", 0);
		if (uploadedAt <= 0 || now - uploadedAt > (long long) ttlDays * 86400)
			continue;

		out.found = true;
		out.fileId = GetJsonString (line, "fileId", "");
		out.filename = GetJsonString (line, "filename", "");
		out.bytes = GetJsonInt64 (line, "bytes", 0);
	}
	return out;
}

void	AppendCache (const std::string& sha, const std::string& purpose, const std::string& base,
					const std::string& fileId, const std::string& filename, long long bytes)
{
	std::error_code ec;
	const fs::path path = CachePath ();
	fs::create_directories (path.parent_path (), ec);

	std::ofstream out (path, std::ios::binary | std::ios::app);
	if (!out)
		return;

	out << "{\"sha256\":\"" << JsonEscape (sha) << "\""
		<< ",\"purpose\":\"" << JsonEscape (purpose) << "\""
		<< ",\"base\":\"" << JsonEscape (base) << "\""
		<< ",\"fileId\":\"" << JsonEscape (fileId) << "\""
		<< ",\"filename\":\"" << JsonEscape (filename) << "\""
		<< ",\"bytes\":" << bytes
		<< ",\"uploadedAt\":" << NowEpoch () << "}\n";
}

int	CacheLineCount ()
{
	std::ifstream in (CachePath (), std::ios::binary);
	if (!in)
		return 0;

	int			count = 0;
	std::string line;
	while (std::getline (in, line)) {
		if (!line.empty ())
			++count;
	}
	return count;
}

// --- Responses ---------------------------------------------------------------

std::string	ErrorJson (const std::string& message)
{
	return "{\"ok\":false,\"error\":\"" + JsonEscape (message) + "\"}";
}

std::string	ApiMessage (const HttpResult& r, const std::string& fallback)
{
	std::string message = fallback;

	rapidjson::Document d;
	d.Parse (r.body.c_str ());
	if (!d.HasParseError () && d.IsObject ()) {
		if (d.HasMember ("error")) {
			const auto& e = d["error"];
			if (e.IsObject () && e.HasMember ("message") && e["message"].IsString ())
				message = e["message"].GetString ();
			else if (e.IsString ())
				message = e.GetString ();
		} else if (d.HasMember ("message") && d["message"].IsString ()) {
			message = d["message"].GetString ();
		}
	}

	if (r.status > 0)
		message += " (HTTP " + std::to_string (r.status) + ")";
	return message;
}

bool	ParseUploadedFile (const std::string& body, std::string* fileId, std::string* filename,
						 long long* bytes, std::string* purpose)
{
	rapidjson::Document d;
	d.Parse (body.c_str ());
	if (d.HasParseError () || !d.IsObject () || !d.HasMember ("id") || !d["id"].IsString ())
		return false;

	*fileId = d["id"].GetString ();
	if (d.HasMember ("filename") && d["filename"].IsString ())
		*filename = d["filename"].GetString ();
	if (d.HasMember ("bytes") && d["bytes"].IsNumber ()) {
		if (d["bytes"].IsInt64 ())
			*bytes = d["bytes"].GetInt64 ();
		else if (d["bytes"].IsUint64 ())
			*bytes = (long long) d["bytes"].GetUint64 ();
		else if (d["bytes"].IsInt ())
			*bytes = d["bytes"].GetInt ();
	}
	if (d.HasMember ("purpose") && d["purpose"].IsString ())
		*purpose = d["purpose"].GetString ();
	return !fileId->empty ();
}

bool	IsFileId (const std::string& id)
{
	if (id.empty () || id.size () > 128)
		return false;
	for (const char c : id) {
		const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
						(c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
		if (!ok)
			return false;
	}
	return true;
}

} // namespace

// --- Public API --------------------------------------------------------------

std::string	CheckDocument (const std::string& absoluteUtf8Path)
{
	const fs::path	path = PathFromUtf8 (absoluteUtf8Path);
	const Kind		kind = KindOf (absoluteUtf8Path);

	const unsigned long long maxBytes = MaxBytes (kind);
	if (maxBytes == 0)
		return "unsupported document format: " + Utf8FromPath (path.extension ()) +
			   " (documents: pdf, docx, pptx, xlsx, xls, csv, txt, md, json; images: png, jpg, webp, gif, bmp, tif)";

	std::error_code ec;
	if (!fs::is_regular_file (path, ec))
		return "not a file";

	const unsigned long long size = (unsigned long long) fs::file_size (path, ec);
	if (ec)
		return "cannot read the file size";
	if (size > maxBytes)
		return "file is too large for this format: " + std::to_string (size / (1024 * 1024)) +
			   " MB, the limit is " + std::to_string (maxBytes / (1024 * 1024)) + " MB";

	return std::string ();
}

std::string	ReadDocument (const std::string& payloadJson)
{
	const std::string settings = LoadSettings ();
	const std::string gate = Gate (settings);
	if (!gate.empty ())
		return ErrorJson (gate);

	const std::string path = GetJsonString (payloadJson, "path", "");
	const std::string requested = GetJsonString (payloadJson, "purpose", "auto");
	if (path.empty ())
		return ErrorJson ("missing path");

	std::string absolute, error;
	if (!ResolveReadPath (path, &absolute, &error))
		return ErrorJson (error);

	std::error_code ec;
	if (!fs::is_regular_file (PathFromUtf8 (absolute), ec))
		return ErrorJson ("not a file");

	const Kind	kind = KindOf (absolute);
	const auto	size = (unsigned long long) fs::file_size (PathFromUtf8 (absolute), ec);
	if (ec)
		return ErrorJson ("cannot read the file size");

	const unsigned long long maxBytes = MaxBytes (kind);
	if (maxBytes == 0)
		return ErrorJson ("unsupported document format");
	if (size > maxBytes)
		return ErrorJson ("file is too large for this format");

	std::string purpose;
	if (!PurposeFor (kind, requested, &purpose, &error))
		return ErrorJson (error);

	const std::string base = BaseUrl (settings);
	const int ttlDays = CacheTtlDays (settings);
	const std::string filename = FileName (absolute);

	const std::string sha = Sha256File (absolute, &error);
	if (sha.empty ())
		return ErrorJson (error);

	const CachedDoc cached = LookupCache (sha, purpose, base, ttlDays);
	if (cached.found && !cached.fileId.empty ()) {
		AuditEvent ("docReadCache", path, "fileId=" + cached.fileId);
		return "{\"ok\":true,\"fileId\":\"" + JsonEscape (cached.fileId) + "\""
			   ",\"filename\":\"" + JsonEscape (cached.filename.empty () ? filename : cached.filename) + "\""
			   ",\"bytes\":" + std::to_string (cached.bytes) +
			   ",\"purpose\":\"" + JsonEscape (purpose) + "\""
			   ",\"cached\":true,\"ttlDays\":" + std::to_string (ttlDays) +
			   ",\"model\":\"" + JsonEscape (DocModel (settings)) + "\"}";
	}

	std::vector<MultipartPart> parts;
	parts.push_back ({ "purpose", "", "", "", purpose });
	parts.push_back ({ "expires_after[anchor]", "", "", "", "created_at" });
	parts.push_back ({ "expires_after[seconds]", "", "", "", std::to_string ((long long) ttlDays * 86400) });
	parts.push_back ({ "file", filename, "application/octet-stream", absolute, "" });

	const HttpResult result = PostMultipart (base + "/files", GetJsonString (settings, "apiKey", ""), parts);
	if (!result.ok)
		return ErrorJson (ApiMessage (result, "document upload failed"));

	std::string	fileId, uploadedName;
	long long	uploadedBytes = 0;
	std::string	uploadedPurpose;
	if (!ParseUploadedFile (result.body, &fileId, &uploadedName, &uploadedBytes, &uploadedPurpose))
		return ErrorJson ("unexpected Files API response");

	AppendCache (sha, purpose, base, fileId, uploadedName.empty () ? filename : uploadedName, uploadedBytes);
	AuditEvent ("docRead", path, "fileId=" + fileId + ", bytes=" + std::to_string (uploadedBytes) +
								", purpose=" + purpose);

	return "{\"ok\":true,\"fileId\":\"" + JsonEscape (fileId) + "\""
		   ",\"filename\":\"" + JsonEscape (uploadedName.empty () ? filename : uploadedName) + "\""
		   ",\"bytes\":" + std::to_string (uploadedBytes) +
		   ",\"purpose\":\"" + JsonEscape (uploadedPurpose.empty () ? purpose : uploadedPurpose) + "\""
		   ",\"cached\":false,\"ttlDays\":" + std::to_string (ttlDays) +
		   ",\"model\":\"" + JsonEscape (DocModel (settings)) + "\"}";
}

std::string	OcrDocument (const std::string& payloadJson)
{
	const std::string settings = LoadSettings ();
	const std::string gate = Gate (settings);
	if (!gate.empty ())
		return ErrorJson (gate);

	const std::string path = GetJsonString (payloadJson, "path", "");
	if (path.empty ())
		return ErrorJson ("missing path");

	std::string absolute, error;
	if (!ResolveReadPath (path, &absolute, &error))
		return ErrorJson (error);

	const Kind kind = KindOf (absolute);
	if (kind != Kind::Pdf && kind != Kind::Word && kind != Kind::Ppt && kind != Kind::Image)
		return ErrorJson ("OCR is for PDF/Word/PowerPoint/images; use doc_read for other formats");

	const std::string base = BaseUrl (settings);
	const std::string filename = FileName (absolute);

	std::vector<MultipartPart> parts;
	parts.push_back ({ "purpose", "", "", "", "text_recognition" });
	parts.push_back ({ "file", filename, "application/octet-stream", absolute, "" });

	const HttpResult result = PostMultipart (base + "/v1/tools/ocr", GetJsonString (settings, "apiKey", ""),
											  parts, 300000);
	if (!result.ok)
		return ErrorJson (ApiMessage (result, "OCR request failed"));

	rapidjson::Document d;
	d.Parse (result.body.c_str ());
	if (d.HasParseError () || !d.IsObject ())
		return ErrorJson ("unexpected OCR response");
	if (d.HasMember ("error"))
		return ErrorJson (ApiMessage (result, "OCR failed"));
	if (!d.HasMember ("page_count") || !d["page_count"].IsInt ())
		return ErrorJson ("OCR response has no page count");
	if (!d.HasMember ("pages") || !d["pages"].IsArray ())
		return ErrorJson ("OCR response has no pages");

	const int pageCount = d["page_count"].GetInt ();
	int firstPage = GetJsonInt (payloadJson, "firstPage", 1);
	int lastPage = GetJsonInt (payloadJson, "lastPage", pageCount);
	if (pageCount <= 0)
		return ErrorJson ("OCR returned no pages");
	if (firstPage < 1) firstPage = 1;
	if (lastPage < 1 || lastPage > pageCount) lastPage = pageCount;
	if (firstPage > lastPage)
		return ErrorJson ("invalid page range");

	const int		maxPageChars = 20000;
	const long long	maxTotalChars = 200000;
	long long		total = 0;
	bool			truncated = false;

	std::string out = "{\"ok\":true,\"pageCount\":" + std::to_string (pageCount) +
					  ",\"firstPage\":" + std::to_string (firstPage) +
					  ",\"lastPage\":" + std::to_string (lastPage) + ",\"pages\":[";

	const auto& pages = d["pages"];
	bool first = true;
	for (rapidjson::SizeType i = 0; i < pages.Size (); ++i) {
		const auto& page = pages[i];
		if (!page.IsObject () || !page.HasMember ("index") || !page["index"].IsInt ())
			continue;

		const int index = page["index"].GetInt ();		// 0-based
		if (index + 1 < firstPage || index + 1 > lastPage)
			continue;

		std::string text;
		if (page.HasMember ("text") && page["text"].IsString ())
			text = page["text"].GetString ();

		if ((int) text.size () > maxPageChars) {
			text = text.substr (0, maxPageChars) + "…";
			truncated = true;
		}
		if (total + (long long) text.size () > maxTotalChars) {
			const long long left = maxTotalChars - total;
			if (left > 0)
				text = text.substr (0, (size_t) left) + "…";
			else
				text.clear ();
			truncated = true;
		}
		total += (long long) text.size ();

		if (!first)
			out += ",";
		first = false;
		out += "{\"index\":" + std::to_string (index) + ",\"text\":\"" + JsonEscape (text) + "\"}";
	}
	out += "],\"truncated\":";
	out += truncated ? "true" : "false";
	out += "}";

	AuditEvent ("docOcr", path, "pages=" + std::to_string (firstPage) + "-" + std::to_string (lastPage));
	return out;
}

std::string	DocInfo (const std::string& payloadJson)
{
	const std::string settings = LoadSettings ();
	const std::string gate = Gate (settings);
	if (!gate.empty ())
		return ErrorJson (gate);

	const std::string fileId = GetJsonString (payloadJson, "fileId", "");
	if (!IsFileId (fileId))
		return ErrorJson ("invalid fileId");

	const HttpResult result = HttpGet (BaseUrl (settings) + "/files/" + fileId,
									   GetJsonString (settings, "apiKey", ""));
	if (!result.ok)
		return ErrorJson (ApiMessage (result, "file info failed"));

	return "{\"ok\":true,\"file\":" + result.body + "}";
}

std::string	DocCleanup (const std::string& payloadJson)
{
	const std::string settings = LoadSettings ();
	const std::string gate = Gate (settings);
	if (!gate.empty ())
		return ErrorJson (gate);

	const std::string fileId = GetJsonString (payloadJson, "fileId", "");
	if (!IsFileId (fileId))
		return ErrorJson ("invalid fileId");

	const HttpResult result = HttpDelete (BaseUrl (settings) + "/files/" + fileId,
										  GetJsonString (settings, "apiKey", ""));
	if (!result.ok)
		return ErrorJson (ApiMessage (result, "file deletion failed"));

	AuditEvent ("docCleanup", "fileId=" + fileId, "deleted");
	return "{\"ok\":true,\"fileId\":\"" + JsonEscape (fileId) + "\",\"deleted\":true}";
}

std::string	DocsStatus ()
{
	const std::string settings = LoadSettings ();

	return "{\"cloudDocs\":" + std::string (GetJsonBool (settings, "cloudDocs", false) ? "true" : "false") +
		   ",\"provider\":\"" + JsonEscape (GetJsonString (settings, "provider", "deepseek")) + "\""
		   ",\"docModel\":\"" + JsonEscape (DocModel (settings)) + "\""
		   ",\"cacheTtlDays\":" + std::to_string (CacheTtlDays (settings)) +
		   ",\"cacheEntries\":" + std::to_string (CacheLineCount ()) + "}";
}

} // namespace nordlab
