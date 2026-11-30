// *****************************************************************************
// NordLabAI - asynchronous request queue
// *****************************************************************************

#include "NordLabAsync.hpp"
#include "NordLabCatalog.hpp"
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

// A failed provider request carries its explanation in the body
// ({"error":{"message":"..."}}). Dropping it left the page with a bare
// "HTTP 400", so pull the message out and pass it along with the body.
std::string	ProviderMessage (const std::string& body)
{
	const std::size_t error = body.find ("\"error\"");
	if (error == std::string::npos)
		return std::string ();

	const std::size_t message = body.find ("\"message\"", error);
	if (message == std::string::npos)
		return std::string ();

	const std::size_t colon = body.find (':', message);
	const std::size_t quote = (colon == std::string::npos) ? std::string::npos : body.find ('"', colon);
	if (quote == std::string::npos)
		return std::string ();

	std::string out;
	for (std::size_t i = quote + 1; i < body.size (); ++i) {
		if (body[i] == '\\' && i + 1 < body.size ()) {
			out += body[++i];
			continue;
		}
		if (body[i] == '"')
			break;
		out += body[i];
	}
	if (out.size () > 400)
		out = out.substr (0, 400) + "…";
	return out;
}

std::string	ResultJson (const std::string& id, const HttpResult& r)
{
	std::string out = "{\"id\":\"" + JsonEscape (id) + "\",\"ok\":";
	out += r.ok ? "true" : "false";
	out += ",\"status\":" + std::to_string (r.status);
	if (r.ok) {
		out += ",\"body\":\"" + JsonEscape (r.body) + "\"";
	} else {
		std::string message = r.error;
		const std::string provider = ProviderMessage (r.body);
		if (!provider.empty ())
			message += " — " + provider;
		out += ",\"error\":\"" + JsonEscape (message) + "\"";
		if (!r.body.empty ())
			out += ",\"body\":\"" + JsonEscape (r.body.substr (0, 4000)) + "\"";
	}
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

namespace {

// Names from catalog/unsafe_commands.json (tools/unsafe_commands.json).
// Falls back to the known crashers if the catalog file is missing.
std::vector<std::string>	UnsafeCommandNames ()
{
	static std::once_flag once;
	static std::vector<std::string> names;

	std::call_once (once, [] () {
		const std::string json = CatalogUnsafeCommands ();
		std::size_t pos = 0;
		while (pos < json.size ()) {
			const std::size_t key = json.find ("\"name\"", pos);
			if (key == std::string::npos)
				break;
			const std::size_t colon = json.find (':', key + 6);
			const std::size_t q1 = (colon == std::string::npos) ? std::string::npos : json.find ('"', colon + 1);
			const std::size_t q2 = (q1 == std::string::npos) ? std::string::npos : json.find ('"', q1 + 1);
			if (q1 == std::string::npos || q2 == std::string::npos)
				break;
			names.push_back (json.substr (q1 + 1, q2 - q1 - 1));
			pos = q2 + 1;
		}
		if (names.empty ()) {
			names.push_back ("RedrawCurrentDatabase");
			names.push_back ("RebuildCurrentDatabase");
			names.push_back ("QuitArchicad");
		}
	});
	return names;
}

bool	IsUnsafeTapirEnvelope (const std::string& envelope, std::string* reason)
{
	for (const std::string& name : UnsafeCommandNames ()) {
		if (name.empty ())
			continue;
		const std::string needle = std::string ("\"commandName\":\"") + name + "\"";
		if (envelope.find (needle) != std::string::npos) {
			if (reason != nullptr) {
				*reason = std::string ("blocked: ") + name +
					" crashes or hangs Archicad 27 when called from NordLabAI";
			}
			return true;
		}
	}
	return false;
}

} // namespace

void	StartTapir (const std::string& requestId, const std::string& envelope)
{
	std::thread ([requestId, envelope] () {
		HttpResult	result;
		std::string	blockedReason;
		if (envelope.empty ()) {
			result.ok = false;
			result.error = "empty tapir envelope";
		} else if (IsUnsafeTapirEnvelope (envelope, &blockedReason)) {
			result.ok = true;
			result.status = 200;
			result.body = std::string ("{\"succeeded\":false,\"error\":{\"message\":\"") +
				JsonEscape (blockedReason) + "\"},\"nordlabError\":\"" +
				JsonEscape (blockedReason) + "\"}";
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
