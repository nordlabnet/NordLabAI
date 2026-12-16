// *****************************************************************************
// NordLabAI - palette implementation
// *****************************************************************************

#include	"NordLabPalette.hpp"
#include	"NordLabSettings.hpp"
#include	"NordLabSecrets.hpp"
#include "NordLabLicense.hpp"
#include "NordLabHttp.hpp"
#include "NordLabCatalog.hpp"
#include "NordLabAsync.hpp"
#include "NordLabPorts.hpp"
#include "NordLabBase64.hpp"
#include "NordLabWorkspace.hpp"
#include "NordLabFiles.hpp"
#include "NordLabDocs.hpp"
#include "NordLabScenarios.hpp"
#include "NordLabScenarioPalette.hpp"
#include "NordLabLocalization.hpp"

#include	<filesystem>
#include	<string>
#include	<cstdlib>

#ifdef _WIN32
#include	<windows.h>
#include	<shellapi.h>
#endif

namespace fs = std::filesystem;

// --- Static data -------------------------------------------------------------

const short	NordLabPalette::kDialogResIds[NordLabPalette::KindCount] = { 32500, 32501, 32502, 32504 };
const short	NordLabPalette::kDataResIds[NordLabPalette::KindCount]   = { 100, 101, 102, 105 };

const GS::Guid	NordLabPalette::kGuids[NordLabPalette::KindCount] = {
	GS::Guid ("{A1111111-1111-4111-8111-111111111111}"),
	GS::Guid ("{A2222222-2222-4222-8222-222222222222}"),
	GS::Guid ("{A3333333-3333-4333-8333-333333333333}"),
	GS::Guid ("{A4444444-4444-4444-8444-444444444444}")
};

GS::Ref<NordLabPalette>	NordLabPalette::instances[NordLabPalette::KindCount];

// --- Helpers -----------------------------------------------------------------

static GS::UniString	LoadHtmlFromResource (short resId)
{
	GS::UniString	content;
	GSHandle		data = RSLoadResource ('DATA', ACAPI_GetOwnResModule (), resId);
	if (data != nullptr) {
		content.Append (*data, BMhGetSize (data));
		BMhKill (&data);
	}
	return content;
}

static Int32	GetKindOfPaletteId (Int32 paletteId)
{
	for (Int32 i = 0; i < NordLabPalette::KindCount; ++i) {
		if (paletteId == (Int32) GS::CalculateHashValue (NordLabPalette::kGuids[i]))
			return i;
	}
	return -1;
}

// --- Filesystem helpers for the "Start" panel --------------------------------

static std::string	DefaultWorkspaceFolder ()
{
	const char*	profile = std::getenv ("USERPROFILE");
	if (profile != nullptr)
		return std::string (profile) + "\\Documents";
	return std::string (".");
}

static std::string	JsonEscape (const std::string& in)
{
	return nordlab::JsonEscape (in);
}

// Reads a single string argument passed from the page.
static std::string	JSString (const GS::Ref<JS::Base>& param)
{
	GS::Ref<JS::Value> value = GS::DynamicCast<JS::Value> (param);
	if (value != nullptr && value->GetType () == JS::Value::STRING)
		return NordLabUtf8 (value->GetString ().ToCStr ().Get ());
	return std::string ();
}

// Returns {"path":"...","entries":[{"name":"...","dir":true},...]}
static GS::UniString	ListFolderJson (const GS::UniString& requested)
{
	fs::path	dir;
	if (requested.IsEmpty ())
		dir = fs::path (DefaultWorkspaceFolder ());
	else
		dir = fs::path (NordLabUtf8 (requested.ToCStr ().Get ()));

	std::string	json = "{\"path\":\"" + JsonEscape (dir.string ()) + "\",\"entries\":[";
	bool		first = true;

	try {
		if (fs::exists (dir) && fs::is_directory (dir)) {
			for (const auto& entry : fs::directory_iterator (dir)) {
				const bool isDir = entry.is_directory ();
				std::string name = NordLabPathUtf8 (entry.path ().filename ());
				if (name.empty ())
					continue;
				if (!first)
					json += ",";
				first = false;
				json += "{\"name\":\"" + JsonEscape (name) + "\",\"dir\":";
				json += isDir ? "true" : "false";
				json += "}";
			}
		}
	} catch (...) {
		// unreadable folder: report it empty rather than failing the page
	}

	json += "]}";
	return GS::UniString (json.c_str ());
}

// --- Palette class -----------------------------------------------------------

// The help page is embedded once per UI language: DATA 105 is Russian, then EN, DE
// and ES follow. Everything else keeps the single page from kDataResIds.
static short	DataResId (NordLabPalette::Kind kind)
{
	if (kind == NordLabPalette::Help) {
		static const short helpResIds[] = { 106, 107, 108, 105 };	// EN, DE, ES, RU
		const int language = nordlab::LanguageIndex ();
		return helpResIds[(language >= 0 && language < 4) ? language : 0];
	}
	return NordLabPalette::kDataResIds[kind];
}

NordLabPalette::NordLabPalette (Kind kind_) :
	DG::Palette (ACAPI_GetOwnResModule (), kDialogResIds[kind_], ACAPI_GetOwnResModule (), kGuids[kind_]),
	kind (kind_),
	browser (GetReference (), BrowserId)
{
	Attach (*this);
	// A web page squeezed into a full-width strip under the toolbar is unusable
	// and hard to pull out again: allow docking at the sides only.
	DisableDock (DG_DOCK_HORIZONTAL);
	BeginEventProcessing ();
	SetTitle (GS::UniString (nordlab::PaletteTitle ((int) kind_).c_str (), CC_UTF8));
	InitBrowserControl ();
}

NordLabPalette::~NordLabPalette ()
{
	EndEventProcessing ();
}

bool	NordLabPalette::HasInstance (Kind kind)
{
	return instances[kind] != nullptr;
}

void	NordLabPalette::CreateInstance (Kind kind)
{
	DBASSERT (!HasInstance (kind));
	instances[kind] = new NordLabPalette (kind);
	ACAPI_KeepInMemory (true);
}

NordLabPalette&	NordLabPalette::GetInstance (Kind kind)
{
	DBASSERT (HasInstance (kind));
	return *instances[kind];
}

void	NordLabPalette::DestroyInstance (Kind kind)
{
	instances[kind] = nullptr;
}

void	NordLabPalette::DestroyAll ()
{
	for (Int32 i = 0; i < KindCount; ++i)
		instances[i] = nullptr;
}

void	NordLabPalette::ShowOrHide (Kind kind)
{
	if (HasInstance (kind) && GetInstance (kind).IsVisible ())
		GetInstance (kind).Hide ();
	else
		ShowKind (kind);
}

void	NordLabPalette::ShowKind (Kind kind)
{
	if (!HasInstance (kind))
		CreateInstance (kind);
	// Opened from a button in another palette, Settings or Commands otherwise stays
	// behind the palette that was clicked, and looks as if nothing happened.
	GetInstance (kind).Show ();
	GetInstance (kind).BringToFront ();
}

bool	NordLabPalette::ExecuteScript (const GS::UniString& js)
{
	return browser.ExecuteJS (js);
}

void	NordLabPalette::InitBrowserControl ()
{
	browser.LoadHTML (LoadHtmlFromResource (DataResId (kind)));
	RegisterBridge ();
}

// --- JS bridge ---------------------------------------------------------------
// The page reaches C++ through window.NordLab.
// M0 exposes diagnostics only; real commands arrive with the recipe engine.

void	NordLabPalette::RegisterBridge ()
{
	JS::Object*	js = new JS::Object ("NordLab");
	const Kind	paletteKind = kind;

	js->AddItem (new JS::Function ("ping", [paletteKind] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		GS::UniString	answer ("pong from palette ");
		answer.Append (GS::UniString::Printf ("%d", (Int32) paletteKind));
		return new JS::Value (answer);
	}));

	// UI language of the running Archicad ("en", "de", "es", "ru"). The page uses it
	// when the interface language is "auto", so the palette speaks the language of
	// the Archicad it runs in (navigator.language is the browser locale instead).
	js->AddItem (new JS::Function ("archicadLanguage", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		static const char* codes[] = { "en", "de", "es", "ru" };
		const int language = nordlab::LanguageIndex ();
		return new JS::Value (GS::UniString (codes[(language >= 0 && language < 4) ? language : 0]));
	}));

	js->AddItem (new JS::Function ("identity", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		GS::UniString	info (NORDLABAI_NAME);
		info.Append (" dev=");
		info.Append (GS::UniString::Printf ("%u", (UInt32) NORDLABAI_DEVELOPER_ID));
		info.Append (" mdid=");
		info.Append (GS::UniString::Printf ("%u", (UInt32) NORDLABAI_MDID));
		return new JS::Value (info);
	}));

	// --- "Start" panel: workspace files -------------------------------------
	js->AddItem (new JS::Function ("fsList", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		GS::UniString	path;
		GS::Ref<JS::Value> value = GS::DynamicCast<JS::Value> (param);
		if (value != nullptr && value->GetType () == JS::Value::STRING)
			path = value->GetString ();
		return new JS::Value (ListFolderJson (path));
	}));

	js->AddItem (new JS::Function ("workspacePath", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (DefaultWorkspaceFolder ().c_str ()));
	}));

	js->AddItem (new JS::Function ("dataDir", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::DataDir ().c_str ()));
	}));

	// --- single root folder: the only place the AI and scenarios may touch ---
	js->AddItem (new JS::Function ("dataRoot", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::RootDir ().c_str ()));
	}));

	js->AddItem (new JS::Function ("dataEnsure", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::EnsureRoot ().c_str ()));
	}));

	js->AddItem (new JS::Function ("dataList", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::ListDir (JSString (param)).c_str ()));
	}));

	js->AddItem (new JS::Function ("dataMkdir", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::MakeDir (JSString (param)).c_str ()));
	}));

	js->AddItem (new JS::Function ("dataTrash", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::TrashEntry (JSString (param)).c_str ()));
	}));

	js->AddItem (new JS::Function ("dataSelfTest", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::SelfTest ().c_str ()));
	}));

	// Attach a file to the dialog: picker + copy into data/in/attachments/<dialog>.
	js->AddItem (new JS::Function ("pickFile", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::PickDocument (JSString (param)).c_str ()));
	}));

	// --- AI document reading (DeepSeek Files API / OCR) ---------------------
	js->AddItem (new JS::Function ("docRead", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::ReadDocument (JSString (param)).c_str ()));
	}));

	js->AddItem (new JS::Function ("docOcr", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::OcrDocument (JSString (param)).c_str ()));
	}));

	js->AddItem (new JS::Function ("docInfo", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::DocInfo (JSString (param)).c_str ()));
	}));

	js->AddItem (new JS::Function ("docCleanup", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::DocCleanup (JSString (param)).c_str ()));
	}));

	js->AddItem (new JS::Function ("docStatus", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::DocsStatus ().c_str ()));
	}));

	// --- scenario packages and the scenario palette -------------------------
	js->AddItem (new JS::Function ("scenarioList", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::ScenarioList ().c_str ()));
	}));

	// Delete from the scenario library: the package moves to trash, never vanishes.
	js->AddItem (new JS::Function ("scenarioDelete", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::DeleteScenario (
			nordlab::GetJsonString (JSString (param), "id", "")).c_str ()));
	}));

	js->AddItem (new JS::Function ("scenarioRead", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::ScenarioRead (JSString (param)).c_str ()));
	}));

	js->AddItem (new JS::Function ("scenarioWrite", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::ScenarioWrite (JSString (param)).c_str ()));
	}));

	js->AddItem (new JS::Function ("scenarioUiWrite", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::ScenarioUiWrite (JSString (param)).c_str ()));
	}));

	js->AddItem (new JS::Function ("scenarioSave", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::ScenarioSave (JSString (param)).c_str ()));
	}));

	js->AddItem (new JS::Function ("scenarioValuesLoad", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::ScenarioValuesLoad (JSString (param)).c_str ()));
	}));

	js->AddItem (new JS::Function ("scenarioValuesSave", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::ScenarioValuesSave (JSString (param)).c_str ()));
	}));

	js->AddItem (new JS::Function ("scenarioOpen", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		const std::string raw = JSString (param);
		const std::string id = nordlab::GetJsonString (raw, "id", "");
		const std::string context = nordlab::GetJsonString (raw, "context", "");
		return new JS::Value (GS::UniString (NordLabScenarioPalette::Open (id, context).c_str ()));
	}));

	js->AddItem (new JS::Function ("scenarioEvent", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		const std::string raw = JSString (param);
		const std::string id = nordlab::GetJsonString (raw, "id", "");
		const std::string eventJson = nordlab::GetJsonString (raw, "eventJson", "");
		NordLabScenarioPalette::DeliverEvent (id, eventJson);
		return new JS::Value (GS::UniString ("ok"));
	}));

	js->AddItem (new JS::Function ("showPalette", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		const std::string which = JSString (param);
		if (which == "settings")
			NordLabPalette::ShowKind (NordLabPalette::Settings);
		else if (which == "commands")
			NordLabPalette::ShowKind (NordLabPalette::Commands);
		else if (which == "application")
			NordLabPalette::ShowKind (NordLabPalette::Application);
		return new JS::Value (GS::UniString ("ok"));
	}));

	// Upload/OCR run on a worker thread: the page polls pollEvents() for the result.
	js->AddItem (new JS::Function ("docStart", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		GS::UniString payload;
		GS::Ref<JS::Value> value = GS::DynamicCast<JS::Value> (param);
		if (value != nullptr && value->GetType () == JS::Value::STRING)
			payload = value->GetString ();

		const std::string	raw = NordLabUtf8 (payload.ToCStr ().Get ());
		const std::string	id = nordlab::GetJsonString (raw, "id", "");
		const std::string	json = nordlab::Base64Decode (nordlab::GetJsonString (raw, "jsonB64", ""));
		nordlab::StartDocRead (id.empty () ? std::string ("doc") : id, json);
		return new JS::Value (GS::UniString ("started"));
	}));

	js->AddItem (new JS::Function ("docOcrStart", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		GS::UniString payload;
		GS::Ref<JS::Value> value = GS::DynamicCast<JS::Value> (param);
		if (value != nullptr && value->GetType () == JS::Value::STRING)
			payload = value->GetString ();

		const std::string	raw = NordLabUtf8 (payload.ToCStr ().Get ());
		const std::string	id = nordlab::GetJsonString (raw, "id", "");
		const std::string	json = nordlab::Base64Decode (nordlab::GetJsonString (raw, "jsonB64", ""));
		nordlab::StartDocOcr (id.empty () ? std::string ("ocr") : id, json);
		return new JS::Value (GS::UniString ("started"));
	}));

	js->AddItem (new JS::Function ("csvWrite", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::WriteCsv (JSString (param)).c_str ()));
	}));

	js->AddItem (new JS::Function ("openFolder", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::OpenFolder (JSString (param)).c_str ()));
	}));

	// A link in the chat opens in the system browser; a path is revealed in
	// Explorer. Nothing is executed: ShellExecute only gets "open" on an http(s)
	// URL or explorer.exe /select on an existing file.
	js->AddItem (new JS::Function ("openUrl", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
#ifdef _WIN32
		const std::string url = JSString (param);
		if (url.rfind ("http://", 0) != 0 && url.rfind ("https://", 0) != 0)
			return new JS::Value (GS::UniString ("{\"ok\":false,\"error\":\"only http(s) links are opened\"}"));
		const HINSTANCE result = ::ShellExecuteW (nullptr, L"open", nordlab::ToWide (url).c_str (),
												  nullptr, nullptr, SW_SHOWNORMAL);
		const bool ok = reinterpret_cast<INT_PTR> (result) > 32;
		return new JS::Value (GS::UniString (ok ? "{\"ok\":true}"
												: "{\"ok\":false,\"error\":\"the system could not open the link\"}"));
#else
		return new JS::Value (GS::UniString ("{\"ok\":false,\"error\":\"not supported on this platform\"}"));
#endif
	}));

	// Settings, "Claude by subscription": open the Claude Desktop extension that ships next
	// to the .apx (installer: apx\NordLabAI.mcpb; build-all: dist\NordLabAI.mcpb, one folder
	// up). Only this fixed file is opened; Claude Desktop then asks the user to install it.
	js->AddItem (new JS::Function ("connectClaude", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
#ifdef _WIN32
		std::error_code ec;
		const fs::path	dir = fs::path (nordlab::ModuleDir ());
		fs::path		bundle;
		for (const fs::path& candidate : { dir / "NordLabAI.mcpb", dir.parent_path () / "NordLabAI.mcpb" }) {
			if (fs::is_regular_file (candidate, ec)) { bundle = candidate; break; }
		}
		if (bundle.empty ())
			return new JS::Value (GS::UniString ("{\"ok\":false,\"error\":\"missing\"}"));
		const HINSTANCE result = ::ShellExecuteW (nullptr, L"open", bundle.wstring ().c_str (),
												  nullptr, nullptr, SW_SHOWNORMAL);
		const INT_PTR code = reinterpret_cast<INT_PTR> (result);
		if (code > 32)
			return new JS::Value (GS::UniString ("{\"ok\":true}"));
		// No program is registered for .mcpb: Claude Desktop is not installed.
		if (code == SE_ERR_NOASSOC || code == SE_ERR_ASSOCINCOMPLETE)
			return new JS::Value (GS::UniString ("{\"ok\":false,\"error\":\"no-claude\"}"));
		return new JS::Value (GS::UniString (("{\"ok\":false,\"error\":\"ShellExecute " + std::to_string (code) + "\"}").c_str ()));
#else
		return new JS::Value (GS::UniString ("{\"ok\":false,\"error\":\"not supported on this platform\"}"));
#endif
	}));

	// Settings, "other programs": where the MCP server and a Node to run it are, so the
	// palette can show a ready config. Installed: <dir>\apx\NordLabAI.apx, <dir>\mcp\server,
	// <dir>\mcp\node.exe. Built with build-all: <repo>\dist\<ver>\, <repo>\mcp\server,
	// Node from PATH.
	js->AddItem (new JS::Function ("mcpPaths", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		std::error_code ec;
		const fs::path	dir = fs::path (nordlab::ModuleDir ());
		std::string		server, node;
		for (const fs::path& base : { dir.parent_path (), dir.parent_path ().parent_path () }) {
			const fs::path index = base / "mcp" / "server" / "index.js";
			if (fs::is_regular_file (index, ec)) {
				server = index.string ();
				const fs::path bundled = base / "mcp" / "node.exe";
				if (fs::is_regular_file (bundled, ec))
					node = bundled.string ();
				break;
			}
		}
		return new JS::Value (GS::UniString (("{\"server\":\"" + JsonEscape (server) + "\",\"node\":\"" +
											  JsonEscape (node) + "\"}").c_str ()));
	}));

	js->AddItem (new JS::Function ("revealPath", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
#ifdef _WIN32
		std::string raw = JSString (param);
		while (!raw.empty () && (raw.back () == '.' || raw.back () == ',' || raw.back () == ';' ||
								 raw.back () == '"' || raw.back () == '\'' || raw.back () == ' '))
			raw.pop_back ();
		if (raw.empty ())
			return new JS::Value (GS::UniString ("{\"ok\":false,\"error\":\"empty path\"}"));

		std::error_code ec;
		fs::path		path = fs::path (nordlab::ToWide (raw));
		if (path.is_relative ()) {
			const std::string root = nordlab::RootDir ();
			if (root.empty ())
				return new JS::Value (GS::UniString ("{\"ok\":false,\"error\":\"root folder is not set\"}"));
			path = fs::path (nordlab::ToWide (root)) / path;
		}
		if (!fs::exists (path, ec))
			return new JS::Value (GS::UniString ("{\"ok\":false,\"error\":\"path not found: " + JsonEscape (raw) + "\"}"));

		const std::wstring args = L"/select,\"" + path.wstring () + L"\"";
		const HINSTANCE result = ::ShellExecuteW (nullptr, L"open", L"explorer.exe", args.c_str (),
												  nullptr, SW_SHOWNORMAL);
		const bool ok = reinterpret_cast<INT_PTR> (result) > 32;
		return new JS::Value (GS::UniString (ok ? "{\"ok\":true}"
												: "{\"ok\":false,\"error\":\"cannot open the folder\"}"));
#else
		return new JS::Value (GS::UniString ("{\"ok\":false,\"error\":\"not supported on this platform\"}"));
#endif
	}));

	js->AddItem (new JS::Function ("settingsExport", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::ExportSettings ().c_str ()));
	}));

	js->AddItem (new JS::Function ("settingsImport", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::ImportSettings ().c_str ()));
	}));

	// --- settings -----------------------------------------------------------
	// List separator of the Windows region: the CSV delimiter Excel expects here.
	js->AddItem (new JS::Function ("listSeparator", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
#ifdef _WIN32
		wchar_t		separator[8] = { 0 };
		const int	length = ::GetLocaleInfoEx (LOCALE_NAME_USER_DEFAULT, LOCALE_SLIST, separator, 8);
		if (length > 1)
			return new JS::Value (GS::UniString (nordlab::FromWide (separator, length - 1).c_str (), CC_UTF8));
#endif
		return new JS::Value (GS::UniString (";"));
	}));

	// --- License page ----------------------------------------------------------
	// Status is read from memory; actions talk to the license server on a worker
	// thread and are polled, like the provider test.
	// Settings, "Archicad for other programs": every running Archicad with its project.
	// {"id":".."} -> "started"; archicadInstancesPoll {"id":".."} -> "" while scanning.
	js->AddItem (new JS::Function ("archicadInstancesStart", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		std::string payload;
		GS::Ref<JS::Value> value = GS::DynamicCast<JS::Value> (param);
		if (value != nullptr && value->GetType () == JS::Value::STRING)
			payload = NordLabUtf8 (value->GetString ().ToCStr ().Get ());
		const std::string id = nordlab::GetJsonString (payload, "id", "");
		if (id.empty ())
			return new JS::Value (GS::UniString ("{\"nordlabError\":\"empty id\"}"));
		nordlab::StartArchicadInstances (id);
		return new JS::Value (GS::UniString ("started"));
	}));

	js->AddItem (new JS::Function ("archicadInstancesPoll", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		std::string payload;
		GS::Ref<JS::Value> value = GS::DynamicCast<JS::Value> (param);
		if (value != nullptr && value->GetType () == JS::Value::STRING)
			payload = NordLabUtf8 (value->GetString ().ToCStr ().Get ());
		const std::string id = nordlab::GetJsonString (payload, "id", "");
		return new JS::Value (GS::UniString (nordlab::PollArchicadInstances (id).c_str (), CC_UTF8));
	}));

	js->AddItem (new JS::Function ("licenseStatus", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::LicenseStatusJson ().c_str (), CC_UTF8));
	}));

	// {"id":"...","action":"activate|deactivate|trial|validate","key":"NLAI-..."}
	js->AddItem (new JS::Function ("licenseStart", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		std::string payload;
		GS::Ref<JS::Value> value = GS::DynamicCast<JS::Value> (param);
		if (value != nullptr && value->GetType () == JS::Value::STRING)
			payload = NordLabUtf8 (value->GetString ().ToCStr ().Get ());
		const std::string id = nordlab::GetJsonString (payload, "id", "");
		if (id.empty ())
			return new JS::Value (GS::UniString ("{\"nordlabError\":\"empty id\"}"));
		nordlab::StartLicenseAction (id, payload);
		return new JS::Value (GS::UniString ("started"));
	}));

	js->AddItem (new JS::Function ("licensePoll", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		std::string id;
		GS::Ref<JS::Value> value = GS::DynamicCast<JS::Value> (param);
		if (value != nullptr && value->GetType () == JS::Value::STRING)
			id = NordLabUtf8 (value->GetString ().ToCStr ().Get ());
		return new JS::Value (GS::UniString (nordlab::PollLicenseAction (id).c_str (), CC_UTF8));
	}));

	// Offline activation: the request code for a key, and the license text back from the website.
	js->AddItem (new JS::Function ("licenseRequestCode", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		std::string key;
		GS::Ref<JS::Value> value = GS::DynamicCast<JS::Value> (param);
		if (value != nullptr && value->GetType () == JS::Value::STRING)
			key = NordLabUtf8 (value->GetString ().ToCStr ().Get ());
		return new JS::Value (GS::UniString (nordlab::LicenseRequestCode (key).c_str (), CC_UTF8));
	}));

	js->AddItem (new JS::Function ("licenseImport", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		std::string text;
		GS::Ref<JS::Value> value = GS::DynamicCast<JS::Value> (param);
		if (value != nullptr && value->GetType () == JS::Value::STRING)
			text = NordLabUtf8 (value->GetString ().ToCStr ().Get ());
		return new JS::Value (GS::UniString (nordlab::LicenseImport (text).c_str (), CC_UTF8));
	}));

	// Settings without key values; "keys" lists which ones are stored.
	js->AddItem (new JS::Function ("settingsLoad", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::SettingsForUi ().c_str (), CC_UTF8));
	}));

	// Stores one key typed in Settings: {"name":"provider:openai","value":"sk-..."}.
	// Keys only travel from the page to the store, never back.
	js->AddItem (new JS::Function ("secretSet", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		std::string payload;
		GS::Ref<JS::Value> value = GS::DynamicCast<JS::Value> (param);
		if (value != nullptr && value->GetType () == JS::Value::STRING)
			payload = NordLabUtf8 (value->GetString ().ToCStr ().Get ());
		const std::string name = nordlab::GetJsonString (payload, "name", "");
		std::string		  secret = nordlab::GetJsonString (payload, "value", "");
		while (!secret.empty () && (secret.back () == ' ' || secret.back () == '\t'))
			secret.pop_back ();
		while (!secret.empty () && (secret.front () == ' ' || secret.front () == '\t'))
			secret.erase (0, 1);
		const bool valid = !secret.empty () && (name.rfind ("provider:", 0) == 0 || name.rfind ("search:", 0) == 0);
		return new JS::Value (GS::UniString ((valid && nordlab::WriteSecret (name, secret)) ? "ok" : "error"));
	}));

	// Removes one stored key ("provider:openai", "search:brave"...).
	js->AddItem (new JS::Function ("secretDelete", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		std::string name;
		GS::Ref<JS::Value> value = GS::DynamicCast<JS::Value> (param);
		if (value != nullptr && value->GetType () == JS::Value::STRING)
			name = NordLabUtf8 (value->GetString ().ToCStr ().Get ());
		const bool valid = name.rfind ("provider:", 0) == 0 || name.rfind ("search:", 0) == 0;
		return new JS::Value (GS::UniString ((valid && nordlab::WriteSecret (name, std::string ())) ? "ok" : "error"));
	}));

	js->AddItem (new JS::Function ("settingsSave", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		std::string json;
		GS::Ref<JS::Value> value = GS::DynamicCast<JS::Value> (param);
		if (value != nullptr && value->GetType () == JS::Value::STRING)
			json = NordLabUtf8 (value->GetString ().ToCStr ().Get ());
		return new JS::Value (GS::UniString (nordlab::SaveSettings (json).c_str ()));
	}));

	// --- Settings "Check": provider test on a worker thread ------------------
	// This used to call PostJson directly from the bridge, which froze Archicad
	// for up to three minutes while the model answered.
	js->AddItem (new JS::Function ("providerTestStart", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		GS::UniString payload;
		GS::Ref<JS::Value> value = GS::DynamicCast<JS::Value> (param);
		if (value != nullptr && value->GetType () == JS::Value::STRING)
			payload = value->GetString ();

		const std::string	raw = NordLabUtf8 (payload.ToCStr ().Get ());
		const std::string	id = nordlab::GetJsonString (raw, "id", "");
		const std::string	body = nordlab::Base64Decode (nordlab::GetJsonString (raw, "bodyB64", ""));
		if (id.empty ())
			return new JS::Value (GS::UniString ("{\"nordlabError\":\"empty id\"}"));

		nordlab::StartProviderTest (id, body);
		return new JS::Value (GS::UniString ("started"));
	}));

	// Model list of one connection: {"id":"...","provider":"openrouter","refresh":true}.
	// Polled with providerTestPoll.
	js->AddItem (new JS::Function ("modelsStart", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		GS::UniString payload;
		GS::Ref<JS::Value> value = GS::DynamicCast<JS::Value> (param);
		if (value != nullptr && value->GetType () == JS::Value::STRING)
			payload = value->GetString ();

		const std::string	raw = NordLabUtf8 (payload.ToCStr ().Get ());
		const std::string	id = nordlab::GetJsonString (raw, "id", "");
		if (id.empty ())
			return new JS::Value (GS::UniString ("{\"nordlabError\":\"empty id\"}"));
		nordlab::StartModelList (id, nordlab::GetJsonString (raw, "provider", ""),
								 nordlab::GetJsonBool (raw, "refresh", false));
		return new JS::Value (GS::UniString ("started"));
	}));

	js->AddItem (new JS::Function ("providerTestPoll", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		GS::UniString payload;
		GS::Ref<JS::Value> value = GS::DynamicCast<JS::Value> (param);
		if (value != nullptr && value->GetType () == JS::Value::STRING)
			payload = value->GetString ();

		const std::string raw = NordLabUtf8 (payload.ToCStr ().Get ());
		const std::string id = nordlab::GetJsonString (raw, "id", "");
		if (id.empty ())
			return new JS::Value (GS::UniString (""));
		return new JS::Value (GS::UniString (nordlab::PollProviderTest (id).c_str (), CC_UTF8));
	}));

	// --- Tapir bridge: the model's hands ------------------------------------
	// JS builds the full Tapir envelope, C++ only transports it to the JSON server of
	// THIS Archicad (OwnApiPort: 19723 for the first Archicad, 19724 for the second ...).
	//
	// Tapir lives in this same Archicad process and needs the UI thread to execute
	// the command. A blocking HTTP call from the UI thread therefore deadlocked the
	// whole application (GetAddOnVersion was the first command to show it), so the
	// request runs on a worker thread and the page polls its own result slot.
	js->AddItem (new JS::Function ("tapirCallStart", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		GS::UniString payload;
		GS::Ref<JS::Value> value = GS::DynamicCast<JS::Value> (param);
		if (value != nullptr && value->GetType () == JS::Value::STRING)
			payload = value->GetString ();

		const std::string	raw = NordLabUtf8 (payload.ToCStr ().Get ());
		const std::string	id = nordlab::GetJsonString (raw, "id", "");
		const std::string	envelope = nordlab::Base64Decode (nordlab::GetJsonString (raw, "envB64", ""));
		if (id.empty ())
			return new JS::Value (GS::UniString ("{\"nordlabError\":\"empty id\"}"));

		nordlab::StartTapirCall (id, envelope);
		return new JS::Value (GS::UniString ("started"));
	}));

	js->AddItem (new JS::Function ("tapirCallPoll", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		GS::UniString payload;
		GS::Ref<JS::Value> value = GS::DynamicCast<JS::Value> (param);
		if (value != nullptr && value->GetType () == JS::Value::STRING)
			payload = value->GetString ();

		const std::string raw = NordLabUtf8 (payload.ToCStr ().Get ());
		const std::string id = nordlab::GetJsonString (raw, "id", "");
		if (id.empty ())
			return new JS::Value (GS::UniString (""));
		return new JS::Value (GS::UniString (nordlab::PollTapirCall (id).c_str ()));
	}));

	// --- Tapir command catalog (shipped in the plugin folder) ----------------
	js->AddItem (new JS::Function ("catalogIndex", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::CatalogIndex ().c_str ()));
	}));

	js->AddItem (new JS::Function ("catalogMeta", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::CatalogMeta ().c_str ()));
	}));

	js->AddItem (new JS::Function ("catalogGlossary", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::CatalogGlossary ().c_str ()));
	}));

	js->AddItem (new JS::Function ("catalogLabels", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::CatalogLabels ().c_str ()));
	}));

	js->AddItem (new JS::Function ("catalogRecipes", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::CatalogRecipes ().c_str ()));
	}));

	js->AddItem (new JS::Function ("catalogUnsafe", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::CatalogUnsafeCommands ().c_str ()));
	}));

	js->AddItem (new JS::Function ("catalogStatus", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::CatalogStatus ().c_str ()));
	}));

	js->AddItem (new JS::Function ("catalogCommand", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		std::string name;
		GS::Ref<JS::Value> value = GS::DynamicCast<JS::Value> (param);
		if (value != nullptr && value->GetType () == JS::Value::STRING)
			name = NordLabUtf8 (value->GetString ().ToCStr ().Get ());
		return new JS::Value (GS::UniString (nordlab::CatalogCommand (name).c_str ()));
	}));

	// --- asynchronous requests (keep Archicad responsive) --------------------
	// Payloads travel base64-encoded: the bridge gives us one plain string, and
	// hand-written JSON unescaping used to corrupt request bodies.
	js->AddItem (new JS::Function ("chatStart", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		GS::UniString payload;
		GS::Ref<JS::Value> value = GS::DynamicCast<JS::Value> (param);
		if (value != nullptr && value->GetType () == JS::Value::STRING)
			payload = value->GetString ();

		const std::string	raw = NordLabUtf8 (payload.ToCStr ().Get ());
		const std::string	id = nordlab::GetJsonString (raw, "id", "");
		const std::string	body = nordlab::Base64Decode (nordlab::GetJsonString (raw, "bodyB64", ""));
		const std::string	provider = nordlab::Base64Decode (nordlab::GetJsonString (raw, "providerB64", ""));
		nordlab::StartChat (id.empty () ? std::string ("chat") : id, body, provider);
		return new JS::Value (GS::UniString ("started"));
	}));

	js->AddItem (new JS::Function ("tapirStart", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		GS::UniString payload;
		GS::Ref<JS::Value> value = GS::DynamicCast<JS::Value> (param);
		if (value != nullptr && value->GetType () == JS::Value::STRING)
			payload = value->GetString ();

		const std::string	raw = NordLabUtf8 (payload.ToCStr ().Get ());
		const std::string	id = nordlab::GetJsonString (raw, "id", "");
		const std::string	envelope = nordlab::Base64Decode (nordlab::GetJsonString (raw, "envB64", ""));
		nordlab::StartTapir (id.empty () ? std::string ("tapir") : id, envelope);
		return new JS::Value (GS::UniString ("started"));
	}));

	js->AddItem (new JS::Function ("pollEvents", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::PollEvents ().c_str ()));
	}));

	// --- Plan mode: the only artefact the model may write --------------------
	js->AddItem (new JS::Function ("planLoad", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::LoadPlan ().c_str ()));
	}));

	js->AddItem (new JS::Function ("planSave", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		std::string json;
		GS::Ref<JS::Value> value = GS::DynamicCast<JS::Value> (param);
		if (value != nullptr && value->GetType () == JS::Value::STRING)
			json = NordLabUtf8 (value->GetString ().ToCStr ().Get ());
		return new JS::Value (GS::UniString (nordlab::SavePlan (json).c_str ()));
	}));

	// --- workspaces and dialog history --------------------------------------
	js->AddItem (new JS::Function ("wsList", [] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::Workspaces ().c_str ()));
	}));

	js->AddItem (new JS::Function ("wsCreate", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		const std::string raw = JSString (param);
		return new JS::Value (GS::UniString (nordlab::CreateWorkspace (
			nordlab::GetJsonString (raw, "name", ""),
			nordlab::GetJsonString (raw, "path", "")).c_str ()));
	}));

	js->AddItem (new JS::Function ("wsRename", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		const std::string raw = JSString (param);
		return new JS::Value (GS::UniString (nordlab::RenameWorkspace (
			nordlab::GetJsonString (raw, "id", ""),
			nordlab::Base64Decode (nordlab::GetJsonString (raw, "nameB64", ""))).c_str ()));
	}));

	js->AddItem (new JS::Function ("wsDelete", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::DeleteWorkspace (
			nordlab::GetJsonString (JSString (param), "id", "")).c_str ()));
	}));

	js->AddItem (new JS::Function ("wsInstructions", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::WorkspaceInstructions (
			nordlab::GetJsonString (JSString (param), "id", "")).c_str ()));
	}));

	js->AddItem (new JS::Function ("wsSetInstructions", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		const std::string raw = JSString (param);
		return new JS::Value (GS::UniString (nordlab::SetWorkspaceInstructions (
			nordlab::GetJsonString (raw, "id", ""),
			nordlab::Base64Decode (nordlab::GetJsonString (raw, "textB64", ""))).c_str ()));
	}));

	js->AddItem (new JS::Function ("journalAppend", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::JournalAppend (JSString (param)).c_str ()));
	}));

	js->AddItem (new JS::Function ("journalFind", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::JournalFind (JSString (param)).c_str ()));
	}));

	js->AddItem (new JS::Function ("dlgList", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		return new JS::Value (GS::UniString (nordlab::Dialogs (JSString (param)).c_str ()));
	}));

	js->AddItem (new JS::Function ("dlgCreate", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		const std::string raw = JSString (param);
		return new JS::Value (GS::UniString (nordlab::NewDialog (
			nordlab::GetJsonString (raw, "ws", ""),
			nordlab::GetJsonString (raw, "title", "")).c_str ()));
	}));

	js->AddItem (new JS::Function ("dlgLoad", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		const std::string raw = JSString (param);
		return new JS::Value (GS::UniString (nordlab::LoadDialog (
			nordlab::GetJsonString (raw, "ws", ""),
			nordlab::GetJsonString (raw, "id", "")).c_str ()));
	}));

	js->AddItem (new JS::Function ("dlgAppend", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		const std::string raw = JSString (param);
		return new JS::Value (GS::UniString (nordlab::AppendMessage (
			nordlab::GetJsonString (raw, "ws", ""),
			nordlab::GetJsonString (raw, "id", ""),
			nordlab::Base64Decode (nordlab::GetJsonString (raw, "msgB64", ""))).c_str ()));
	}));

	js->AddItem (new JS::Function ("dlgDelete", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		const std::string raw = JSString (param);
		return new JS::Value (GS::UniString (nordlab::DeleteDialog (
			nordlab::GetJsonString (raw, "ws", ""),
			nordlab::GetJsonString (raw, "id", "")).c_str ()));
	}));

	js->AddItem (new JS::Function ("dlgRename", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		const std::string raw = JSString (param);
		return new JS::Value (GS::UniString (nordlab::RenameDialog (
			nordlab::GetJsonString (raw, "ws", ""),
			nordlab::GetJsonString (raw, "id", ""),
			nordlab::Base64Decode (nordlab::GetJsonString (raw, "titleB64", ""))).c_str ()));
	}));

	js->AddItem (new JS::Function ("webStart", [] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		const std::string raw = JSString (param);
		const std::string id = nordlab::GetJsonString (raw, "id", "");
		const std::string query = nordlab::Base64Decode (nordlab::GetJsonString (raw, "qB64", ""));
		nordlab::StartWebSearch (id.empty () ? std::string ("web") : id, query);
		return new JS::Value (GS::UniString ("started"));
	}));

	browser.RegisterAsynchJSObject (js);
}

// --- Events ------------------------------------------------------------------

void	NordLabPalette::PanelResized (const DG::PanelResizeEvent& ev)
{
	BeginMoveResizeItems ();
	browser.Resize (ev.GetHorizontalChange (), ev.GetVerticalChange ());
	EndMoveResizeItems ();
}

void	NordLabPalette::PanelCloseRequested (const DG::PanelCloseRequestEvent&, bool* accepted)
{
	Hide ();
	*accepted = true;
}

GSErrCode __ACENV_CALL	NordLabPalette::SelectionChangeHandler (const API_Neig*)
{
	// Reserved for pushing selection changes into the palettes (M1).
	return NoError;
}

// --- Palette callback --------------------------------------------------------

GSErrCode __ACENV_CALL	NordLabPalette::PaletteControlCallBack (Int32 paletteId, API_PaletteMessageID messageID, GS::IntPtr param)
{
	const Int32 idx = GetKindOfPaletteId (paletteId);
	if (idx < 0)
		return NoError;

	const Kind kind = (Kind) idx;

	switch (messageID) {
		case APIPalMsg_OpenPalette:
			ShowKind (kind);
			break;

		case APIPalMsg_ClosePalette:
			if (HasInstance (kind))
				GetInstance (kind).Hide ();
			break;

		case APIPalMsg_HidePalette_Begin:
			if (HasInstance (kind) && GetInstance (kind).IsVisible ())
				GetInstance (kind).Hide ();
			break;

		case APIPalMsg_HidePalette_End:
			if (HasInstance (kind) && !GetInstance (kind).IsVisible ())
				GetInstance (kind).Show ();
			break;

		case APIPalMsg_IsPaletteVisible:
			*(reinterpret_cast<bool*> (param)) = HasInstance (kind) && GetInstance (kind).IsVisible ();
			break;

		default:
			break;
	}

	return NoError;
}

GSErrCode	NordLabPalette::RegisterPaletteControlCallBack ()
{
	GSErrCode err = NoError;
	const GSFlags paletteMask = API_PalEnabled_FloorPlan + API_PalEnabled_Section + API_PalEnabled_Elevation +
								API_PalEnabled_InteriorElevation + API_PalEnabled_3D + API_PalEnabled_Detail +
								API_PalEnabled_Worksheet + API_PalEnabled_Layout + API_PalEnabled_DocumentFrom3D;

	for (Int32 i = 0; i < KindCount; ++i) {
		err |= ACAPI_RegisterModelessWindow (GS::CalculateHashValue (kGuids[i]),
											 PaletteControlCallBack,
											 paletteMask,
											 GSGuid2APIGuid (kGuids[i]));
	}
	return err;
}





