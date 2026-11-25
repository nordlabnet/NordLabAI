// *****************************************************************************
// NordLabAI - minimal HTTP(S) POST client (WinHTTP)
// *****************************************************************************

#ifndef NORDLABHTTP_HPP
#define NORDLABHTTP_HPP

#include <string>
#include <vector>

namespace nordlab {

struct HttpResult {
	bool		ok = false;
	int			status = 0;
	std::string	body;
	std::string	error;
};

// One part of a multipart/form-data body. A part with a non-empty filename is
// a file part (filePath); otherwise it is a regular form field (value).
struct MultipartPart {
	std::string	field;
	std::string	filename;
	std::string	contentType;
	std::string	filePath;
	std::string	value;
};

// POST application/json with an optional bearer token.
HttpResult	PostJson (const std::string& url, const std::string& bearer, const std::string& body,
					   int timeoutMs = 120000);

// POST multipart/form-data, streaming file parts from disk (no full copy in RAM).
HttpResult	PostMultipart (const std::string& url, const std::string& bearer,
						   const std::vector<MultipartPart>& parts, int timeoutMs = 300000);

// GET / DELETE with a bearer token and JSON accept header.
HttpResult	HttpGet (const std::string& url, const std::string& bearer, int timeoutMs = 60000);
HttpResult	HttpDelete (const std::string& url, const std::string& bearer, int timeoutMs = 60000);

// GET with one extra header (Brave Search uses X-Subscription-Token).
HttpResult	HttpGetWithHeader (const std::string& url, const std::string& headerName,
							   const std::string& headerValue, int timeoutMs = 30000);

// UTF conversions used by the WinHTTP layer and by the bridge.
std::string	FromWide (const wchar_t* wide, int len);
std::wstring	ToWide (const std::string& utf8);

} // namespace nordlab

#endif // NORDLABHTTP_HPP
