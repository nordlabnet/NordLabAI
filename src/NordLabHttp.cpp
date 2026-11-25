// *****************************************************************************
// NordLabAI - minimal HTTP(S) POST client (WinHTTP)
// *****************************************************************************

#include "APIEnvir.h"		// pulls in <windows.h> through Win32Interface.hpp
#include "NordLabHttp.hpp"

#include <winhttp.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <vector>

#pragma comment (lib, "winhttp.lib")

#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
	#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif

namespace nordlab {

std::wstring	ToWide (const std::string& utf8)
{
	if (utf8.empty ())
		return std::wstring ();

	const int len = ::MultiByteToWideChar (CP_UTF8, 0, utf8.c_str (), (int) utf8.size (), nullptr, 0);
	if (len <= 0)
		return std::wstring ();

	std::wstring out ((size_t) len, L'\0');
	::MultiByteToWideChar (CP_UTF8, 0, utf8.c_str (), (int) utf8.size (), &out[0], len);
	return out;
}

std::string	FromWide (const wchar_t* wide, int len)
{
	if (wide == nullptr || len <= 0)
		return std::string ();

	const int bytes = ::WideCharToMultiByte (CP_UTF8, 0, wide, len, nullptr, 0, nullptr, nullptr);
	if (bytes <= 0)
		return std::string ();

	std::string out ((size_t) bytes, '\0');
	::WideCharToMultiByte (CP_UTF8, 0, wide, len, &out[0], bytes, nullptr, nullptr);
	return out;
}

namespace {

class Handle {
public:
	explicit Handle (HINTERNET h = nullptr) : h_ (h) {}
	~Handle () { if (h_ != nullptr) ::WinHttpCloseHandle (h_); }
	Handle (const Handle&) = delete;
	Handle& operator= (const Handle&) = delete;
	operator HINTERNET () const { return h_; }
	bool valid () const { return h_ != nullptr; }
	void reset (HINTERNET h) { if (h_ != nullptr) ::WinHttpCloseHandle (h_); h_ = h; }
private:
	HINTERNET h_;
};

} // namespace

static HttpResult	HttpDo (const std::wstring& verb, const std::string& url,
						   const std::wstring& extraHeaders, const std::string& body, int timeoutMs)
{
	HttpResult	res;

	if (url.empty ()) {
		res.error = "empty url";
		return res;
	}

	const std::wstring	wurl = ToWide (url);

	URL_COMPONENTS	uc;
	::ZeroMemory (&uc, sizeof (uc));
	uc.dwStructSize = sizeof (uc);

	wchar_t	host[512] = { 0 };
	wchar_t	path[4096] = { 0 };
	uc.lpszHostName = host;
	uc.dwHostNameLength = _countof (host);
	uc.lpszUrlPath = path;
	uc.dwUrlPathLength = _countof (path);

	if (!::WinHttpCrackUrl (wurl.c_str (), 0, 0, &uc)) {
		res.error = "cannot parse url";
		return res;
	}

	const bool	secure = (uc.nScheme == INTERNET_SCHEME_HTTPS);

	// Direct connection by default. A WPAD/PAC system proxy can silently hang
	// both loopback and api.deepseek.com until the timeout (ERROR_WINHTTP_TIMEOUT
	// 12002), which looks like "Archicad froze". An explicit proxy setting will
	// be added later; until then the transport never guesses.
	const bool	loopback = (_wcsicmp (uc.lpszHostName, L"localhost") == 0) ||
						   (_wcsicmp (uc.lpszHostName, L"127.0.0.1") == 0) ||
						   (_wcsicmp (uc.lpszHostName, L"::1") == 0);
	(void) loopback;

	Handle session;
	session.reset (::WinHttpOpen (L"NordLabAI/0.1", WINHTTP_ACCESS_TYPE_NO_PROXY,
								  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
	if (!session.valid ()) {
		res.error = "WinHttpOpen failed";
		return res;
	}

	::WinHttpSetTimeouts (session, timeoutMs, timeoutMs, timeoutMs, timeoutMs);

	Handle connection (::WinHttpConnect (session, uc.lpszHostName, uc.nPort, 0));
	if (!connection.valid ()) {
		res.error = "WinHttpConnect failed";
		return res;
	}

	Handle request (::WinHttpOpenRequest (connection, verb.c_str (), uc.lpszUrlPath, nullptr,
										  WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
										  secure ? WINHTTP_FLAG_SECURE : 0));
	if (!request.valid ()) {
		res.error = "WinHttpOpenRequest failed";
		return res;
	}

	std::wstring	headers = extraHeaders;

	if (!::WinHttpSendRequest (request, headers.c_str (), (DWORD) -1L,
							   (LPVOID) body.data (), (DWORD) body.size (), (DWORD) body.size (), 0)) {
		res.error = "WinHttpSendRequest failed (" + std::to_string (::GetLastError ()) + ")";
		return res;
	}

	if (!::WinHttpReceiveResponse (request, nullptr)) {
		res.error = "WinHttpReceiveResponse failed (" + std::to_string (::GetLastError ()) + ")";
		return res;
	}

	DWORD	statusCode = 0;
	DWORD	statusSize = sizeof (statusCode);
	::WinHttpQueryHeaders (request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
						   WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
	res.status = (int) statusCode;

	char	buffer[8192];
	bool	readFailed = false;

	// WinHttpQueryDataAvailable must be asked again after every drained chunk:
	// the previous do/while stopped as soon as one chunk was consumed and
	// returned a TRUNCATED body ("bad JSON from provider" on the page).
	for (;;) {
		DWORD available = 0;
		if (!::WinHttpQueryDataAvailable (request, &available)) {
			readFailed = true;
			break;
		}
		if (available == 0)
			break;					// end of body

		while (available > 0) {
			const DWORD chunk = available > (DWORD) sizeof (buffer) ? (DWORD) sizeof (buffer) : available;
			DWORD		read = 0;
			if (!::WinHttpReadData (request, buffer, chunk, &read) || read == 0) {
				readFailed = true;
				break;
			}
			res.body.append (buffer, read);
			available -= read;
		}
		if (readFailed)
			break;
	}

	if (readFailed && res.body.empty ()) {
		res.error = "WinHttpReadData failed (" + std::to_string (::GetLastError ()) + ")";
		return res;
	}

	res.ok = (res.status >= 200 && res.status < 300);
	if (!res.ok && res.error.empty ())
		res.error = "HTTP " + std::to_string (res.status);

	return res;
}

HttpResult	PostJson (const std::string& url, const std::string& bearer, const std::string& body, int timeoutMs)
{
	std::wstring headers = L"Content-Type: application/json\r\nAccept: application/json\r\n";
	if (!bearer.empty ()) {
		headers += L"Authorization: Bearer ";
		headers += ToWide (bearer);
		headers += L"\r\n";
	}
	return HttpDo (L"POST", url, headers, body, timeoutMs);
}

HttpResult	HttpGetWithHeader (const std::string& url, const std::string& headerName,
							   const std::string& headerValue, int timeoutMs)
{
	std::wstring headers = L"Accept: application/json\r\n";
	headers += ToWide (headerName);
	headers += L": ";
	headers += ToWide (headerValue);
	headers += L"\r\n";
	return HttpDo (L"GET", url, headers, std::string (), timeoutMs);
}

namespace {

std::wstring	AuthHeaders (const std::string& bearer)
{
	std::wstring headers = L"Accept: application/json\r\n";
	if (!bearer.empty ()) {
		headers += L"Authorization: Bearer ";
		headers += ToWide (bearer);
		headers += L"\r\n";
	}
	return headers;
}

std::string	NowNonce ()
{
	using namespace std::chrono;
	static unsigned counter = 0;
	++counter;
	return std::to_string (duration_cast<milliseconds> (system_clock::now ().time_since_epoch ()).count ()) +
		   "-" + std::to_string (counter);
}

// Header names and filenames must not break the quoted-string syntax.
std::string	QuotePart (const std::string& in)
{
	std::string out;
	out.reserve (in.size ());
	for (const char c : in) {
		if (c == '"')
			out += '\'';
		else if (c != '\r' && c != '\n' && c != '\0')
			out += c;
	}
	return out;
}

bool	WriteAll (HINTERNET request, const char* data, size_t size)
{
	while (size > 0) {
		const DWORD	chunk = (DWORD) (size > 65536 ? 65536 : size);
		DWORD		written = 0;
		if (!::WinHttpWriteData (request, (LPVOID) data, chunk, &written) || written == 0)
			return false;
		data += written;
		size -= written;
	}
	return true;
}

} // namespace

HttpResult	HttpGet (const std::string& url, const std::string& bearer, int timeoutMs)
{
	return HttpDo (L"GET", url, AuthHeaders (bearer), std::string (), timeoutMs);
}

HttpResult	HttpDelete (const std::string& url, const std::string& bearer, int timeoutMs)
{
	return HttpDo (L"DELETE", url, AuthHeaders (bearer), std::string (), timeoutMs);
}

HttpResult	PostMultipart (const std::string& url, const std::string& bearer,
						   const std::vector<MultipartPart>& parts, int timeoutMs)
{
	HttpResult	res;

	if (url.empty ()) {
		res.error = "empty url";
		return res;
	}
	if (parts.empty ()) {
		res.error = "empty multipart body";
		return res;
	}

	const std::string	boundary = "----NordLabBoundary" + NowNonce ();

	// Pre-flight: file sizes and request body length (WinHTTP needs it up front).
	struct PreparedPart {
		std::string	head;
		std::string	value;
		std::string	filePath;
		unsigned long long fileSize = 0;
	};

	std::vector<PreparedPart>	prepared;
	unsigned long long			total = 0;

	for (const MultipartPart& part : parts) {
		PreparedPart p;
		p.head = "--" + boundary + "\r\n";
		p.head += "Content-Disposition: form-data; name=\"" + QuotePart (part.field) + "\"";
		if (!part.filename.empty ())
			p.head += "; filename=\"" + QuotePart (part.filename) + "\"";
		p.head += "\r\n";
		if (!part.filename.empty ()) {
			p.head += "Content-Type: " + (part.contentType.empty () ? std::string ("application/octet-stream")
																	 : part.contentType) + "\r\n";
		}
		p.head += "\r\n";

		if (part.filename.empty ()) {
			p.value = part.value;
			total += p.head.size () + p.value.size () + 2;
		} else {
			std::error_code ec;
			p.filePath = part.filePath;
			p.fileSize = (unsigned long long) std::filesystem::file_size (
				std::filesystem::path (ToWide (part.filePath)), ec);
			if (ec) {
				res.error = "cannot read file: " + part.filePath;
				return res;
			}
			total += p.head.size () + p.fileSize + 2;
		}
		prepared.push_back (p);
	}

	const std::string	closing = "--" + boundary + "--\r\n";
	total += closing.size ();

	if (total > 0xFFFFFFFFull) {
		res.error = "multipart body is too large";
		return res;
	}

	const std::wstring	wurl = ToWide (url);

	URL_COMPONENTS	uc;
	::ZeroMemory (&uc, sizeof (uc));
	uc.dwStructSize = sizeof (uc);

	wchar_t	host[512] = { 0 };
	wchar_t	path[4096] = { 0 };
	uc.lpszHostName = host;
	uc.dwHostNameLength = _countof (host);
	uc.lpszUrlPath = path;
	uc.dwUrlPathLength = _countof (path);

	if (!::WinHttpCrackUrl (wurl.c_str (), 0, 0, &uc)) {
		res.error = "cannot parse url";
		return res;
	}

	const bool	secure = (uc.nScheme == INTERNET_SCHEME_HTTPS);

	Handle session;
	session.reset (::WinHttpOpen (L"NordLabAI/0.1", WINHTTP_ACCESS_TYPE_NO_PROXY,
								  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
	if (!session.valid ()) {
		res.error = "WinHttpOpen failed";
		return res;
	}
	::WinHttpSetTimeouts (session, timeoutMs, timeoutMs, timeoutMs, timeoutMs);

	Handle connection (::WinHttpConnect (session, uc.lpszHostName, uc.nPort, 0));
	if (!connection.valid ()) {
		res.error = "WinHttpConnect failed";
		return res;
	}

	Handle request (::WinHttpOpenRequest (connection, L"POST", uc.lpszUrlPath, nullptr,
										  WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
										  secure ? WINHTTP_FLAG_SECURE : 0));
	if (!request.valid ()) {
		res.error = "WinHttpOpenRequest failed";
		return res;
	}

	std::wstring headers = L"Content-Type: multipart/form-data; boundary=" + ToWide (boundary) + L"\r\n";
	if (!bearer.empty ()) {
		headers += L"Authorization: Bearer ";
		headers += ToWide (bearer);
		headers += L"\r\n";
	}

	if (!::WinHttpSendRequest (request, headers.c_str (), (DWORD) -1L, nullptr, 0,
							   (DWORD) total, 0)) {
		res.error = "WinHttpSendRequest failed (" + std::to_string (::GetLastError ()) + ")";
		return res;
	}

	for (const PreparedPart& p : prepared) {
		if (!WriteAll (request, p.head.data (), p.head.size ()))
			{ res.error = "multipart write failed"; return res; }

		if (p.filePath.empty ()) {
			if (!WriteAll (request, p.value.data (), p.value.size ()))
				{ res.error = "multipart write failed"; return res; }
		} else {
			std::ifstream in (std::filesystem::path (ToWide (p.filePath)), std::ios::binary);
			if (!in) {
				res.error = "cannot open file: " + p.filePath;
				return res;
			}

			std::vector<char> buffer (65536);
			while (in) {
				in.read (buffer.data (), (std::streamsize) buffer.size ());
				const std::streamsize read = in.gcount ();
				if (read <= 0)
					break;
				if (!WriteAll (request, buffer.data (), (size_t) read))
					{ res.error = "multipart file write failed"; return res; }
			}
		}

		const char crlf[2] = { '\r', '\n' };
		if (!WriteAll (request, crlf, 2))
			{ res.error = "multipart write failed"; return res; }
	}

	if (!WriteAll (request, closing.data (), closing.size ()))
		{ res.error = "multipart write failed"; return res; }

	if (!::WinHttpReceiveResponse (request, nullptr)) {
		res.error = "WinHttpReceiveResponse failed (" + std::to_string (::GetLastError ()) + ")";
		return res;
	}

	DWORD	statusCode = 0;
	DWORD	statusSize = sizeof (statusCode);
	::WinHttpQueryHeaders (request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
						   WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
	res.status = (int) statusCode;

	char	buffer[8192];
	for (;;) {
		DWORD available = 0;
		if (!::WinHttpQueryDataAvailable (request, &available) || available == 0)
			break;

		while (available > 0) {
			const DWORD chunk = available > (DWORD) sizeof (buffer) ? (DWORD) sizeof (buffer) : available;
			DWORD		read = 0;
			if (!::WinHttpReadData (request, buffer, chunk, &read) || read == 0)
				break;
			res.body.append (buffer, read);
			available -= read;
		}
	}

	res.ok = (res.status >= 200 && res.status < 300);
	if (!res.ok && res.error.empty ())
		res.error = "HTTP " + std::to_string (res.status);
	return res;
}

} // namespace nordlab
