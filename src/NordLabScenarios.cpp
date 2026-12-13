// *****************************************************************************
// NordLabAI - scenario packages (implementation)
// *****************************************************************************

#include "NordLabScenarios.hpp"
#include "NordLabFiles.hpp"
#include "NordLabHttp.hpp"
#include "NordLabSettings.hpp"

#include <document.h>
#include <prettywriter.h>
#include <stringbuffer.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace nordlab {

namespace {

fs::path	PathFromUtf8 (const std::string& s)
{
	return fs::path (ToWide (s));
}

std::string	Utf8FromPath (const fs::path& p)
{
	const std::wstring w = p.wstring ();
	return FromWide (w.c_str (), (int) w.size ());
}

bool	IsSafeId (const std::string& id)
{
	if (id.size () < 2 || id.size () > 64)
		return false;
	for (size_t i = 0; i < id.size (); ++i) {
		const char c = id[i];
		const bool alnum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
						   (c >= '0' && c <= '9');
		if (i == 0 && !alnum)
			return false;
		if (!alnum && c != '-' && c != '_')
			return false;
	}
	return true;
}

std::string	ErrorJson (const std::string& message)
{
	return "{\"ok\":false,\"error\":\"" + JsonEscape (message) + "\"}";
}

long long	NowEpoch ()
{
	using namespace std::chrono;
	return (long long) duration_cast<seconds> (system_clock::now ().time_since_epoch ()).count ();
}

fs::path	ScenariosDir ()
{
	std::error_code ec;
	const fs::path dir = PathFromUtf8 (RootDir ()) / "scenarios";
	fs::create_directories (dir, ec);
	return dir;
}

fs::path	ScenarioDir (const std::string& id)
{
	return ScenariosDir () / PathFromUtf8 (id);
}

fs::path	ValuesPath (const std::string& id)
{
	return PathFromUtf8 (RootDir ()) / "data" / "tmp" / "values" / (id + ".json");
}

fs::path	ContextPath (const std::string& id)
{
	return PathFromUtf8 (RootDir ()) / "data" / "tmp" / "contexts" / (id + ".json");
}

bool	ReadFile (const fs::path& path, std::string* text)
{
	std::ifstream in (path, std::ios::binary);
	if (!in)
		return false;
	std::ostringstream ss;
	ss << in.rdbuf ();
	*text = ss.str ();
	return true;
}

bool	WriteFile (const fs::path& path, const std::string& text)
{
	std::error_code ec;
	fs::create_directories (path.parent_path (), ec);

	std::ofstream out (path, std::ios::binary | std::ios::trunc);
	if (!out)
		return false;
	out.write (text.data (), (std::streamsize) text.size ());
	return out.good ();
}

std::string	Serialize (const rapidjson::Value& value, bool pretty = true)
{
	rapidjson::StringBuffer buffer;
	if (pretty) {
		rapidjson::PrettyWriter<rapidjson::StringBuffer> writer (buffer);
		value.Accept (writer);
	} else {
		rapidjson::Writer<rapidjson::StringBuffer> writer (buffer);
		value.Accept (writer);
	}
	return std::string (buffer.GetString (), buffer.GetSize ());
}

bool	ParseObject (const std::string& text, rapidjson::Document* doc)
{
	doc->Parse (text.c_str ());
	return !doc->HasParseError () && doc->IsObject ();
}

std::string	ManifestStatus (const rapidjson::Value& manifest)
{
	if (manifest.HasMember ("status") && manifest["status"].IsString ())
		return manifest["status"].GetString ();
	return "draft";
}

bool	ManifestHasUi (const fs::path& dir)
{
	std::error_code ec;
	return fs::is_regular_file (dir / "ui.html", ec);
}

} // namespace

std::string	ScenarioList ()
{
	std::error_code ec;
	std::string		out = "[";
	bool			first = true;

	for (const auto& entry : fs::directory_iterator (ScenariosDir (), ec)) {
		if (ec || !entry.is_directory (ec))
			continue;

		const std::string id = Utf8FromPath (entry.path ().filename ());
		if (!IsSafeId (id))
			continue;

		std::string text;
		if (!ReadFile (entry.path () / "scenario.json", &text))
			continue;

		rapidjson::Document doc;
		if (!ParseObject (text, &doc))
			continue;

		const std::string title = doc.HasMember ("title") && doc["title"].IsString ()
									  ? doc["title"].GetString () : id;
		const std::string desc = doc.HasMember ("description") && doc["description"].IsString ()
									 ? doc["description"].GetString () : "";
		const std::string status = ManifestStatus (doc);
		const std::string effects = doc.HasMember ("effects") && doc["effects"].IsString ()
										? doc["effects"].GetString () : "write";
		const bool aiSteps = doc.HasMember ("aiSteps") && doc["aiSteps"].IsBool () ? doc["aiSteps"].GetBool () : false;

		const int params = doc.HasMember ("params") && doc["params"].IsArray ()
							   ? (int) doc["params"].Size () : 0;
		const int steps = doc.HasMember ("steps") && doc["steps"].IsArray ()
							  ? (int) doc["steps"].Size () : 0;

		if (!first)
			out += ",";
		first = false;

		out += "{\"id\":\"" + JsonEscape (id) + "\""
			   ",\"title\":\"" + JsonEscape (title) + "\""
			   ",\"description\":\"" + JsonEscape (desc) + "\""
			   ",\"status\":\"" + JsonEscape (status) + "\""
			   ",\"effects\":\"" + JsonEscape (effects) + "\""
			   ",\"aiSteps\":" + (aiSteps ? "true" : "false") +
			   ",\"ui\":" + (ManifestHasUi (entry.path ()) ? "true" : "false") +
			   ",\"params\":" + std::to_string (params) +
			   ",\"steps\":" + std::to_string (steps) + "}";
	}

	out += "]";
	return out;
}

std::string	ScenarioRead (const std::string& id)
{
	if (!IsSafeId (id))
		return ErrorJson ("invalid scenario id");

	std::string text;
	if (!ReadFile (ScenarioDir (id) / "scenario.json", &text))
		return ErrorJson ("scenario not found");

	rapidjson::Document doc;
	if (!ParseObject (text, &doc))
		return ErrorJson ("scenario.json is not a JSON object");

	return "{\"ok\":true,\"id\":\"" + JsonEscape (id) + "\",\"scenario\":" + Serialize (doc) + "}";
}

std::string	ScenarioStatus (const std::string& id)
{
	if (!IsSafeId (id))
		return std::string ();
	std::string text;
	if (!ReadFile (ScenarioDir (id) / "scenario.json", &text))
		return std::string ();
	rapidjson::Document doc;
	if (!ParseObject (text, &doc))
		return std::string ();
	return ManifestStatus (doc);
}

std::string	ScenarioWrite (const std::string& payloadJson)
{
	rapidjson::Document payload;
	if (!ParseObject (payloadJson, &payload))
		return ErrorJson ("scenario payload is not a JSON object");

	const rapidjson::Value* manifest = &payload;
	if (payload.HasMember ("scenario") && payload["scenario"].IsObject ())
		manifest = &payload["scenario"];

	rapidjson::Document doc;
	doc.CopyFrom (*manifest, doc.GetAllocator ());

	if (!doc.HasMember ("id") || !doc["id"].IsString ())
		return ErrorJson ("scenario.id is required");
	const std::string id = doc["id"].GetString ();
	if (!IsSafeId (id))
		return ErrorJson ("invalid scenario id (use a-z, 0-9, '-' and '_')");

	if (!doc.HasMember ("title") || !doc["title"].IsString () || std::string (doc["title"].GetString ()).empty ())
		doc.AddMember ("title", rapidjson::Value (id.c_str (), doc.GetAllocator ()).Move (), doc.GetAllocator ());

	if (!doc.HasMember ("params") || !doc["params"].IsArray ())
		doc.AddMember ("params", rapidjson::Value (rapidjson::kArrayType).Move (), doc.GetAllocator ());
	if (!doc.HasMember ("steps") || !doc["steps"].IsArray ())
		doc.AddMember ("steps", rapidjson::Value (rapidjson::kArrayType).Move (), doc.GetAllocator ());
	if (!doc.HasMember ("status") || !doc["status"].IsString ())
		doc.AddMember ("status", rapidjson::Value ("draft", doc.GetAllocator ()).Move (), doc.GetAllocator ());

	if (doc.HasMember ("updatedAt"))
		doc["updatedAt"].SetInt64 (NowEpoch ());
	else
		doc.AddMember ("updatedAt", rapidjson::Value (NowEpoch ()).Move (), doc.GetAllocator ());

	std::error_code ec;
	fs::create_directories (ScenarioDir (id), ec);

	if (!WriteFile (ScenarioDir (id) / "scenario.json", Serialize (doc)))
		return ErrorJson ("cannot write scenario.json");

	AuditEvent ("scenarioWrite", "scenarios/" + id, "draft");
	return "{\"ok\":true,\"id\":\"" + JsonEscape (id) + "\"}";
}

std::string	ScenarioUiWrite (const std::string& payloadJson)
{
	rapidjson::Document payload;
	if (!ParseObject (payloadJson, &payload))
		return ErrorJson ("payload is not a JSON object");
	if (!payload.HasMember ("id") || !payload["id"].IsString ())
		return ErrorJson ("id is required");
	if (!payload.HasMember ("html") || !payload["html"].IsString ())
		return ErrorJson ("html is required");

	const std::string id = payload["id"].GetString ();
	if (!IsSafeId (id))
		return ErrorJson ("invalid scenario id");

	const std::string html = payload["html"].GetString ();
	if (html.empty ())
		return ErrorJson ("html is empty");
	if (html.size () > 2 * 1024 * 1024)
		return ErrorJson ("ui.html is larger than 2 MB");

	std::error_code ec;
	fs::create_directories (ScenarioDir (id), ec);
	if (!WriteFile (ScenarioDir (id) / "ui.html", html))
		return ErrorJson ("cannot write ui.html");

	AuditEvent ("scenarioUi", "scenarios/" + id, "ui.html");
	return "{\"ok\":true,\"id\":\"" + JsonEscape (id) + "\"}";
}

std::string	DeleteScenario (const std::string& id)
{
	if (!IsSafeId (id))
		return ErrorJson ("bad scenario id");

	const fs::path	dir = ScenarioDir (id);
	std::error_code ec;
	if (!fs::exists (dir, ec))
		return ErrorJson ("scenario not found");

	// Deletion stays recoverable: the package moves to <root>\trash\<date>\scenarios.
	std::time_t	now = std::time (nullptr);
	std::tm		tmLocal = {};
#if defined (_WIN32)
	localtime_s (&tmLocal, &now);
#else
	localtime_r (&now, &tmLocal);
#endif
	char stamp[16] = { 0 };
	std::strftime (stamp, sizeof (stamp), "%Y-%m-%d", &tmLocal);

	const fs::path	trashDir = PathFromUtf8 (RootDir ()) / "trash" / stamp / "scenarios";
	fs::create_directories (trashDir, ec);
	fs::path target = trashDir / PathFromUtf8 (id);
	for (int i = 2; i < 100 && fs::exists (target, ec); ++i)
		target = trashDir / PathFromUtf8 (id + "-" + std::to_string (i));

	fs::rename (dir, target, ec);
	if (ec) {
		// Another volume or a locked file: copy the package, then drop the original.
		ec.clear ();
		fs::copy (dir, target, fs::copy_options::recursive, ec);
		if (ec)
			return ErrorJson ("cannot move the scenario to trash");
		ec.clear ();
		fs::remove_all (dir, ec);
	}

	AuditEvent ("scenarioDelete", "scenarios/" + id, Utf8FromPath (target));
	return "{\"ok\":true,\"id\":\"" + JsonEscape (id) + "\",\"trash\":\"" + JsonEscape (Utf8FromPath (target)) + "\"}";
}

std::string	ScenarioSave (const std::string& id)
{
	if (!IsSafeId (id))
		return ErrorJson ("invalid scenario id");

	std::string text;
	if (!ReadFile (ScenarioDir (id) / "scenario.json", &text))
		return ErrorJson ("scenario not found");

	rapidjson::Document doc;
	if (!ParseObject (text, &doc))
		return ErrorJson ("scenario.json is not a JSON object");

	if (doc.HasMember ("status"))
		doc["status"].SetString ("saved", doc.GetAllocator ());
	else
		doc.AddMember ("status", rapidjson::Value ("saved", doc.GetAllocator ()).Move (), doc.GetAllocator ());

	if (doc.HasMember ("savedAt"))
		doc["savedAt"].SetInt64 (NowEpoch ());
	else
		doc.AddMember ("savedAt", rapidjson::Value (NowEpoch ()).Move (), doc.GetAllocator ());

	if (!WriteFile (ScenarioDir (id) / "scenario.json", Serialize (doc)))
		return ErrorJson ("cannot write scenario.json");

	// Snapshot the manifest and the custom UI, if any.
	const fs::path versionDir = ScenarioDir (id) / "versions" / std::to_string (NowEpoch ());
	std::error_code ec;
	fs::create_directories (versionDir, ec);
	WriteFile (versionDir / "scenario.json", Serialize (doc));

	std::string ui;
	if (ReadFile (ScenarioDir (id) / "ui.html", &ui))
		WriteFile (versionDir / "ui.html", ui);

	AuditEvent ("scenarioSave", "scenarios/" + id, "saved");
	return "{\"ok\":true,\"id\":\"" + JsonEscape (id) + "\"}";
}

std::string	ScenarioValuesLoad (const std::string& payloadJson)
{
	rapidjson::Document payload;
	if (!ParseObject (payloadJson, &payload))
		return ErrorJson ("payload is not a JSON object");
	if (!payload.HasMember ("id") || !payload["id"].IsString ())
		return ErrorJson ("id is required");

	const std::string id = payload["id"].GetString ();
	if (!IsSafeId (id))
		return ErrorJson ("invalid scenario id");

	const std::string projectKey = payload.HasMember ("projectKey") && payload["projectKey"].IsString ()
									   ? payload["projectKey"].GetString () : "untitled";

	std::string text;
	if (!ReadFile (ValuesPath (id), &text))
		return "{}";

	rapidjson::Document doc;
	if (!ParseObject (text, &doc))
		return "{}";
	if (!doc.HasMember (projectKey.c_str ()) || !doc[projectKey.c_str ()].IsObject ())
		return "{}";

	return Serialize (doc[projectKey.c_str ()]);
}

std::string	ScenarioValuesSave (const std::string& payloadJson)
{
	rapidjson::Document payload;
	if (!ParseObject (payloadJson, &payload))
		return ErrorJson ("payload is not a JSON object");
	if (!payload.HasMember ("id") || !payload["id"].IsString ())
		return ErrorJson ("id is required");
	if (!payload.HasMember ("values") || !payload["values"].IsObject ())
		return ErrorJson ("values object is required");

	const std::string id = payload["id"].GetString ();
	if (!IsSafeId (id))
		return ErrorJson ("invalid scenario id");

	const std::string projectKey = payload.HasMember ("projectKey") && payload["projectKey"].IsString ()
									   ? payload["projectKey"].GetString () : "untitled";

	rapidjson::Document store (rapidjson::kObjectType);
	std::string existing;
	if (ReadFile (ValuesPath (id), &existing)) {
		rapidjson::Document old;
		if (ParseObject (existing, &old))
			store.CopyFrom (old, store.GetAllocator ());
	}

	rapidjson::Document values;
	values.CopyFrom (payload["values"], values.GetAllocator ());

	if (store.HasMember (projectKey.c_str ()))
		store.RemoveMember (projectKey.c_str ());
	store.AddMember (rapidjson::Value (projectKey.c_str (), store.GetAllocator ()).Move (), values, store.GetAllocator ());

	if (!WriteFile (ValuesPath (id), Serialize (store)))
		return ErrorJson ("cannot write values");

	return "{\"ok\":true}";
}

std::string	ScenarioContextCacheRead (const std::string& id)
{
	if (!IsSafeId (id))
		return std::string ();

	std::string text;
	if (!ReadFile (ContextPath (id), &text))
		return std::string ();
	return text;
}

std::string	ScenarioContextCacheWrite (const std::string& payloadJson)
{
	rapidjson::Document payload;
	if (!ParseObject (payloadJson, &payload))
		return ErrorJson ("payload is not a JSON object");
	if (!payload.HasMember ("id") || !payload["id"].IsString ())
		return ErrorJson ("id is required");
	if (!payload.HasMember ("context") || !payload["context"].IsObject ())
		return ErrorJson ("context object is required");

	const std::string id = payload["id"].GetString ();
	if (!IsSafeId (id))
		return ErrorJson ("invalid scenario id");

	if (!WriteFile (ContextPath (id), Serialize (payload["context"])))
		return ErrorJson ("cannot write context cache");

	return "{\"ok\":true}";
}

std::string	ScenarioMinimalContext (const std::string& id)
{
	if (!IsSafeId (id))
		return std::string ();

	std::string manifest;
	if (!ReadFile (ScenarioDir (id) / "scenario.json", &manifest))
		return std::string ();

	return "{\"scenario\":" + manifest +
		   ",\"values\":{},\"lists\":{},\"projectKey\":\"untitled\",\"project\":{}}";
}

std::string	ScenarioUiContent (const std::string& id, bool* hasUi)
{
	if (hasUi != nullptr)
		*hasUi = false;
	if (!IsSafeId (id))
		return std::string ();

	std::string html;
	if (!ReadFile (ScenarioDir (id) / "ui.html", &html))
		return std::string ();

	if (hasUi != nullptr)
		*hasUi = true;
	return html;
}

} // namespace nordlab
