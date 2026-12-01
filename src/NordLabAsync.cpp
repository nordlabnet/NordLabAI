// *****************************************************************************
// NordLabAI - asynchronous request queue
// *****************************************************************************

#include "NordLabAsync.hpp"
#include "NordLabCatalog.hpp"
#include "NordLabDocs.hpp"
#include "NordLabHttp.hpp"
#include "NordLabSettings.hpp"

#include <document.h>		// RapidJSON, shipped with the DevKit (search results)

#include <cstdio>
#include <cctype>
#include <map>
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

// The Commands palette gets its own result slots: it cannot share the event queue
// (the chat page polls it and would swallow those events).
std::mutex							callMutex;
std::map<std::string, std::string>	callResults;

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

// Tapir 1.x does not implement the command-list API (GetCommands and friends) that
// the 2.0 catalogue expects; Archicad answers each such call with a modal error.
// Ask the add-on for its version once and refuse to send commands to an old Tapir.
std::mutex			versionMutex;
std::string			g_tapirVersion;
bool				g_tapirVersionKnown = false;

std::string	ParseTapirVersion (const std::string& body)
{
	const std::string	key = "\"version\":\"";
	const std::size_t	start = body.find (key);
	if (start == std::string::npos)
		return std::string ();
	const std::size_t	from = start + key.size ();
	const std::size_t	end = body.find ('"', from);
	if (end == std::string::npos)
		return std::string ();
	return body.substr (from, end - from);
}

bool	TapirTooOld (const std::string& version)
{
	if (version.empty ())
		return false;
	int major = 0;
	for (std::size_t i = 0; i < version.size () && std::isdigit ((unsigned char) version[i]); ++i)
		major = major * 10 + (version[i] - '0');
	return major < 2;
}

std::string	TapirTooOldBody (const std::string& version)
{
	const std::string message = "Tapir " + version +
		" is installed, but NordLabAI needs Tapir 2.0.0. Install the current Tapir add-on and restart Archicad.";
	return std::string ("{\"succeeded\":false,\"error\":{\"message\":\"") + JsonEscape (message) +
		"\"},\"nordlabError\":\"" + JsonEscape (message) + "\"}";
}

std::string	TapirVersion ()		// blocking: only from worker threads
{
	{
		std::lock_guard<std::mutex> lock (versionMutex);
		if (g_tapirVersionKnown)
			return g_tapirVersion;
	}

	const char* envelope =
		"{\"command\":\"API.ExecuteAddOnCommand\",\"parameters\":{\"addOnCommandId\":"
		"{\"commandNamespace\":\"TapirCommand\",\"commandName\":\"GetAddOnVersion\"},"
		"\"addOnCommandParameters\":{}}}";

	std::string version;
	const HttpResult result = PostJson ("http://127.0.0.1:19723/", "", envelope, 5000);
	if (result.ok)
		version = ParseTapirVersion (result.body);

	std::lock_guard<std::mutex> lock (versionMutex);
	g_tapirVersion = version;
	g_tapirVersionKnown = true;
	return version;
}

} // namespace

void	StartTapir (const std::string& requestId, const std::string& envelope)
{
	std::thread ([requestId, envelope] () {
		HttpResult	result;
		std::string	blockedReason;
		const std::string version = TapirVersion ();
		if (TapirTooOld (version)) {
			result.ok = true;
			result.status = 200;
			result.body = TapirTooOldBody (version);
		} else if (envelope.empty ()) {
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

void	StartTapirCall (const std::string& requestId, const std::string& envelope)
{
	std::thread ([requestId, envelope] () {
		HttpResult	result;
		std::string	blockedReason;
		const std::string version = TapirVersion ();
		if (TapirTooOld (version)) {
			result.ok = true;
			result.status = 200;
			result.body = TapirTooOldBody (version);
		} else if (envelope.empty ()) {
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
		const std::string json = ResultJson (requestId, result);
		std::lock_guard<std::mutex> lock (callMutex);
		callResults[requestId] = json;
	}).detach ();
}

std::string	PollTapirCall (const std::string& requestId)
{
	std::lock_guard<std::mutex> lock (callMutex);
	std::map<std::string, std::string>::iterator it = callResults.find (requestId);
	if (it == callResults.end ())
		return std::string ();
	const std::string json = it->second;
	callResults.erase (it);
	return json;
}

void	StartProviderTest (const std::string& requestId, const std::string& body)
{
	std::thread ([requestId, body] () {
		std::string out;
		if (body.empty ()) {
			out = "{\"ok\":false,\"error\":\"empty request body\"}";
		} else {
			const std::string	settings = LoadSettings ();
			std::string			baseUrl = GetJsonString (settings, "url", "https://api.deepseek.com");
			const std::string	apiKey = GetJsonString (settings, "apiKey", "");
			while (!baseUrl.empty () && (baseUrl.back () == '/' || baseUrl.back () == ' '))
				baseUrl.pop_back ();

			if (apiKey.empty ()) {
				out = "{\"ok\":false,\"error\":\"API key is not set in Settings\"}";
			} else {
				const HttpResult result = PostJson (baseUrl + "/chat/completions", apiKey, body, 180000);
				out = std::string ("{\"ok\":") + (result.ok ? "true" : "false");
				out += ",\"status\":" + std::to_string (result.status);
				if (result.ok)
					out += ",\"body\":\"" + JsonEscape (result.body) + "\"";
				else
					out += ",\"error\":\"" + JsonEscape (result.error) + "\"";
				out += "}";
			}
		}
		std::lock_guard<std::mutex> lock (callMutex);
		callResults[requestId] = out;
	}).detach ();
}

std::string	PollProviderTest (const std::string& requestId)
{
	return PollTapirCall (requestId);
}

namespace {

struct SearchHit {
	std::string	title;
	std::string	url;
	std::string	snippet;
};

std::string	KeyForProvider (const std::string& settings, const std::string& provider)
{
	if (provider == "brave")	return GetJsonString (settings, "braveKey", "");
	if (provider == "tavily")	return GetJsonString (settings, "tavilyKey", "");
	if (provider == "serpapi")	return GetJsonString (settings, "serpapiKey", "");
	if (provider == "yandex")	return GetJsonString (settings, "yandexKey", "");
	return std::string ();
}

// "auto" means the first provider that has a key; anything else is explicit.
std::string	ResolveProvider (const std::string& settings, std::string* key)
{
	const std::string wanted = GetJsonString (settings, "searchProvider", "auto");
	if (wanted == "off")
		return std::string ("off");

	if (!wanted.empty () && wanted != "auto") {
		*key = KeyForProvider (settings, wanted);
		return key->empty () ? std::string () : wanted;
	}

	for (const char* candidate : { "brave", "tavily", "serpapi", "yandex" }) {
		const std::string value = KeyForProvider (settings, candidate);
		if (!value.empty ()) {
			*key = value;
			return candidate;
		}
	}
	return std::string ();
}

std::string	UrlEncode (const std::string& in)
{
	std::string out;
	for (unsigned char c : in) {
		if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
			c == '-' || c == '_' || c == '.' || c == '~') {
			out += (char) c;
		} else {
			char buffer[8] = { 0 };
			std::snprintf (buffer, sizeof (buffer), "%%%02X", (unsigned) c);
			out += buffer;
		}
	}
	return out;
}

std::string	JsonHits (const std::string& provider, const std::vector<SearchHit>& hits)
{
	std::string out = "{\"ok\":true,\"provider\":\"" + JsonEscape (provider) + "\",\"results\":[";
	for (size_t i = 0; i < hits.size (); ++i) {
		if (i > 0)
			out += ",";
		out += "{\"title\":\"" + JsonEscape (hits[i].title) + "\",\"url\":\"" + JsonEscape (hits[i].url) +
			   "\",\"snippet\":\"" + JsonEscape (hits[i].snippet) + "\"}";
	}
	out += "]}";
	return out;
}

std::string	TagText (const std::string& block, const std::string& tag)
{
	const std::string open = "<" + tag;
	const std::size_t start = block.find (open);
	if (start == std::string::npos)
		return std::string ();
	const std::size_t after = block.find ('>', start);
	if (after == std::string::npos)
		return std::string ();
	const std::size_t end = block.find ("</" + tag + ">", after);
	if (end == std::string::npos)
		return std::string ();
	return block.substr (after + 1, end - after - 1);
}

bool	ParseBrave (const std::string& body, std::vector<SearchHit>* hits)
{
	rapidjson::Document doc;
	if (doc.Parse (body.c_str ()).HasParseError () || !doc.IsObject ())
		return false;
	const auto web = doc.FindMember ("web");
	if (web == doc.MemberEnd () || !web->value.IsObject ())
		return false;
	const auto results = web->value.FindMember ("results");
	if (results == web->value.MemberEnd () || !results->value.IsArray ())
		return false;

	for (const auto& item : results->value.GetArray ()) {
		if (hits->size () >= 5)
			break;
		SearchHit hit;
		auto take = [&item] (const char* key) -> std::string {
			const auto found = item.FindMember (key);
			return (found != item.MemberEnd () && found->value.IsString ()) ? found->value.GetString () : "";
		};
		hit.title = take ("title");
		hit.url = take ("url");
		hit.snippet = take ("description");
		hits->push_back (hit);
	}
	return true;
}

bool	ParseTavily (const std::string& body, std::vector<SearchHit>* hits)
{
	rapidjson::Document doc;
	if (doc.Parse (body.c_str ()).HasParseError () || !doc.IsObject ())
		return false;
	const auto results = doc.FindMember ("results");
	if (results == doc.MemberEnd () || !results->value.IsArray ())
		return false;

	for (const auto& item : results->value.GetArray ()) {
		if (hits->size () >= 5)
			break;
		SearchHit hit;
		auto take = [&item] (const char* key) -> std::string {
			const auto found = item.FindMember (key);
			return (found != item.MemberEnd () && found->value.IsString ()) ? found->value.GetString () : "";
		};
		hit.title = take ("title");
		hit.url = take ("url");
		hit.snippet = take ("content");
		hits->push_back (hit);
	}
	return true;
}

bool	ParseSerpApi (const std::string& body, std::vector<SearchHit>* hits)
{
	rapidjson::Document doc;
	if (doc.Parse (body.c_str ()).HasParseError () || !doc.IsObject ())
		return false;
	const auto results = doc.FindMember ("organic_results");
	if (results == doc.MemberEnd () || !results->value.IsArray ())
		return false;

	for (const auto& item : results->value.GetArray ()) {
		if (hits->size () >= 5)
			break;
		SearchHit hit;
		auto take = [&item] (const char* key) -> std::string {
			const auto found = item.FindMember (key);
			return (found != item.MemberEnd () && found->value.IsString ()) ? found->value.GetString () : "";
		};
		hit.title = take ("title");
		hit.url = take ("link");
		hit.snippet = take ("snippet");
		hits->push_back (hit);
	}
	return true;
}

bool	ParseYandexXml (const std::string& xml, std::vector<SearchHit>* hits)
{
	std::size_t pos = 0;
	while (hits->size () < 5) {
		const std::size_t start = xml.find ("<doc", pos);
		if (start == std::string::npos)
			break;
		const std::size_t end = xml.find ("</doc>", start);
		if (end == std::string::npos)
			break;
		const std::string block = xml.substr (start, end - start);
		SearchHit hit;
		hit.url = TagText (block, "url");
		hit.title = TagText (block, "title");
		hit.snippet = TagText (block, "passage");
		if (!hit.url.empty ())
			hits->push_back (hit);
		pos = end + 6;
	}
	return true;
}

} // namespace

void	StartWebSearch (const std::string& requestId, const std::string& query)
{
	std::thread ([requestId, query] () {
		const std::string settings = LoadSettings ();
		HttpResult		  result;

		if (query.empty ()) {
			result.ok = false;
			result.error = "empty query";
		} else {
			std::string key;
			const std::string provider = ResolveProvider (settings, &key);
			if (provider == "off") {
				result.ok = false;
				result.error = "web search is disabled in Settings";
			} else if (provider.empty () || key.empty ()) {
				result.ok = false;
				result.error = "web search is not configured: add a key for Brave, Tavily, SerpAPI or Yandex in "
							   "Settings. If you cannot search, answer from your own knowledge and say that you "
							   "could not verify the information.";
			} else {
				std::vector<SearchHit> hits;
				const std::string encoded = UrlEncode (query);

				if (provider == "brave") {
					result = HttpGetWithHeader (
						"https://api.search.brave.com/res/v1/web/search?count=5&extra_snippets=true&q=" + encoded,
						"X-Subscription-Token", key, 30000);
					if (result.ok && !ParseBrave (result.body, &hits)) {
						result.ok = false;
						result.error = "Brave returned an unexpected response";
					}
				} else if (provider == "tavily") {
					const std::string body = "{\"api_key\":\"" + JsonEscape (key) + "\",\"query\":\"" +
											 JsonEscape (query) + "\",\"max_results\":5,\"search_depth\":\"basic\"}";
					result = PostJson ("https://api.tavily.com/search", "", body, 30000);
					if (result.ok && !ParseTavily (result.body, &hits)) {
						result.ok = false;
						result.error = "Tavily returned an unexpected response";
					}
				} else if (provider == "serpapi") {
					result = HttpGet ("https://serpapi.com/search.json?engine=google&num=5&q=" + encoded +
									  "&api_key=" + UrlEncode (key), "", 30000);
					if (result.ok && !ParseSerpApi (result.body, &hits)) {
						result.ok = false;
						result.error = "SerpAPI returned an unexpected response";
					}
				} else if (provider == "yandex") {
					const std::string user = GetJsonString (settings, "yandexUser", "");
					if (user.empty ()) {
						result.ok = false;
						result.error = "Yandex needs both the user name and the key in Settings";
					} else {
						result = HttpGet ("https://yandex.com/search/xml?user=" + UrlEncode (user) +
										  "&key=" + UrlEncode (key) + "&query=" + encoded + "&lr=", "", 30000);
						if (result.ok && !ParseYandexXml (result.body, &hits)) {
							result.ok = false;
							result.error = "Yandex returned an unexpected response";
						}
					}
				}

				if (result.ok) {
					result.body = JsonHits (provider, hits);
					if (hits.empty ())
						result.error = "";
				}
			}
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
