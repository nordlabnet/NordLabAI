// *****************************************************************************
// NordLabAI - minimal HTTP(S) POST client (WinHTTP)
// *****************************************************************************

#include "APIEnvir.h"		// pulls in <windows.h> through Win32Interface.hpp
#include "NordLabHttp.hpp"

#include <winhttp.h>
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

} // namespace nordlab
