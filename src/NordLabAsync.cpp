// *****************************************************************************
// NordLabAI - asynchronous request queue
// *****************************************************************************

#include "NordLabAsync.hpp"
#include "NordLabDocs.hpp"
#include "NordLabHttp.hpp"
#include "NordLabSettings.hpp"

#include <mutex>
#include <thread>
#include <vector>

namespace nordlab {

namespace {

struct Event {
	std::string id;
	std::string json;		// already a JSON object for the page
};

std::mutex			queueMutex;
std::vector<Event>	queue;

void	Push (const std::string& id, const std::string& json)
{
	std::lock_guard<std::mutex> lock (queueMutex);
	queue.push_back (Event { id, json });
}

std::string	ResultJson (const std::string& id, const HttpResult& r)
{
	std::string out = "{\"id\":\"" + JsonEscape (id) + "\",\"ok\":";
	out += r.ok ? "true" : "false";
	out += ",\"status\":" + std::to_string (r.status);
	if (r.ok)
		out += ",\"body\":\"" + JsonEscape (r.body) + "\"";
	else
		out += ",\"error\":\"" + JsonEscape (r.error) + "\"";
	out += "}";
	return out;
}

} // namespace

void	StartChat (const std::string& requestId, const std::string& body)
{
	std::thread ([requestId, body] () {
		const std::string	settings = LoadSettings ();
		std::string			baseUrl = GetJsonString (settings, "url", "https://api.deepseek.com");
		const std::string	apiKey = GetJsonString (settings, "apiKey", "");

		while (!baseUrl.empty () && (baseUrl.back () == '/' || baseUrl.back () == ' '))
			baseUrl.pop_back ();

		HttpResult	result;
		if (apiKey.empty ()) {
			result.ok = false;
			result.error = "API key is not set";
		} else if (body.empty ()) {
			result.ok = false;
			result.error = "empty request body";
		} else {
			result = PostJson (baseUrl + "/chat/completions", apiKey, body, 180000);
		}

		Push (requestId, ResultJson (requestId, result));
	}).detach ();
}

void	StartTapir (const std::string& requestId, const std::string& envelope)
{
	std::thread ([requestId, envelope] () {
		HttpResult	result;
		if (envelope.empty ()) {
			result.ok = false;
			result.error = "empty tapir envelope";
		} else {
			result = PostJson ("http://127.0.0.1:19723/", "", envelope, 180000);
		}
		Push (requestId, ResultJson (requestId, result));
	}).detach ();
}

void	StartWebSearch (const std::string& requestId, const std::string& encodedQuery)
{
	std::thread ([requestId, encodedQuery] () {
		const std::string	settings = LoadSettings ();
		const std::string	token = GetJsonString (settings, "braveKey", "");

		HttpResult	result;
		if (token.empty ()) {
			result.ok = false;
			result.error = "Brave Search key is not set (Settings -> Brave Search API key)";
		} else if (encodedQuery.empty ()) {
			result.ok = false;
			result.error = "empty query";
		} else {
			const std::string url = "https://api.search.brave.com/res/v1/web/search?count=5&extra_snippets=true&q=" +
									encodedQuery;
			result = HttpGetWithHeader (url, "X-Subscription-Token", token, 30000);
		}
		Push (requestId, ResultJson (requestId, result));
	}).detach ();
}

namespace {

// The document functions return their own JSON object; hand it to the page as
// the event body. Transport-level success is always true, the application
// result (ok/error) stays inside the body.
void	PushDocumentResult (const std::string& requestId, const std::string& resultJson)
{
	std::string event = "{\"id\":\"" + JsonEscape (requestId) + "\",\"ok\":true,\"status\":200";
	event += ",\"body\":\"" + JsonEscape (resultJson) + "\"}";
	Push (requestId, event);
}

} // namespace

void	StartDocRead (const std::string& requestId, const std::string& payloadJson)
{
	std::thread ([requestId, payloadJson] () {
		std::string result;
		try {
			result = ReadDocument (payloadJson);
		} catch (...) {
			result = "{\"ok\":false,\"error\":\"document request crashed\"}";
		}
		PushDocumentResult (requestId, result);
	}).detach ();
}

void	StartDocOcr (const std::string& requestId, const std::string& payloadJson)
{
	std::thread ([requestId, payloadJson] () {
		std::string result;
		try {
			result = OcrDocument (payloadJson);
		} catch (...) {
			result = "{\"ok\":false,\"error\":\"OCR request crashed\"}";
		}
		PushDocumentResult (requestId, result);
	}).detach ();
}

std::string	PollEvents ()
{	std::vector<Event>	ready;
	{
		std::lock_guard<std::mutex> lock (queueMutex);
		ready.swap (queue);
	}

	std::string out = "[";
	for (size_t i = 0; i < ready.size (); ++i) {
		if (i > 0)
			out += ",";
		out += ready[i].json;
	}
	out += "]";
	return out;
}

} // namespace nordlab
