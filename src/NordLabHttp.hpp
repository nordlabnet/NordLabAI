// *****************************************************************************
// NordLabAI - minimal HTTP(S) POST client (WinHTTP)
// *****************************************************************************

#ifndef NORDLABHTTP_HPP
#define NORDLABHTTP_HPP

#include <string>

namespace nordlab {

struct HttpResult {
	bool		ok = false;
	int			status = 0;
	std::string	body;
	std::string	error;
};

// POST application/json with an optional bearer token.
HttpResult	PostJson (const std::string& url, const std::string& bearer, const std::string& body,
					   int timeoutMs = 120000);

// GET with one extra header (Brave Search uses X-Subscription-Token).
HttpResult	HttpGetWithHeader (const std::string& url, const std::string& headerName,
							   const std::string& headerValue, int timeoutMs = 30000);

// UTF conversions used by the WinHTTP layer and by the bridge.
std::string	FromWide (const wchar_t* wide, int len);
std::wstring	ToWide (const std::string& utf8);

} // namespace nordlab

#endif // NORDLABHTTP_HPP
