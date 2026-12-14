// *****************************************************************************
// NordLabAI - scenario palette (implementation)
// *****************************************************************************

#include "NordLabScenarioPalette.hpp"
#include "NordLabPalette.hpp"
#include "NordLabScenarios.hpp"
#include "NordLabSettings.hpp"
#include "NordLabLocalization.hpp"

#include <string>
#include <functional>
#include <vector>

using namespace nordlab;

namespace {

const short kScenarioDialogResId = 32503;
const short kScenarioDataResId = 103;
const short kScenarioUiCssResId = 104;

GS::UniString	LoadHtmlFromResource (short resId)
{
	GS::UniString	content;
	GSHandle		data = RSLoadResource ('DATA', ACAPI_GetOwnResModule (), resId);
	if (data != nullptr) {
		content.Append (*data, BMhGetSize (data));
		BMhKill (&data);
	}
	return content;
}

std::string	JSString (const GS::Ref<JS::Base>& param)
{
	GS::Ref<JS::Value> value = GS::DynamicCast<JS::Value> (param);
	if (value != nullptr && value->GetType () == JS::Value::STRING)
		return NordLabUtf8 (value->GetString ().ToCStr ().Get ());
	return std::string ();
}

// A cached context (opened from the Scenarios list) can be days old: add the
// current interface language and the scenario's saved/draft state on every open.
// JSON.parse keeps the last of duplicate keys, so appending them wins.
std::string	WithFreshFacts (const std::string& context, const std::string& scenarioId)
{
	size_t end = context.find_last_of ('}');
	if (end == std::string::npos || context.find ('{') == std::string::npos)
		return context;

	std::string lang = GetJsonString (LoadSettings (), "lang", "");
	if (lang != "en" && lang != "ru" && lang != "de" && lang != "es") {
		static const char* byArchicad[] = { "en", "de", "es", "ru" };
		const int index = LanguageIndex ();
		lang = byArchicad[(index >= 0 && index < 4) ? index : 0];
	}

	std::string extra = ",\"locale\":\"" + lang + "\"";
	const std::string status = ScenarioStatus (scenarioId);
	if (!status.empty ())
		extra += ",\"fileStatus\":\"" + JsonEscape (status) + "\"";

	std::string head = context.substr (0, end);
	// An empty object must not get a leading comma.
	size_t last = head.find_last_not_of (" \t\r\n");
	if (last != std::string::npos && head[last] == '{')
		extra.erase (0, 1);
	return head + extra + "}";
}

// Scenario pages may be written by the AI, and their mistakes must never reach
// Archicad. The CefSharp bridge accepts plain strings only: an object passed to
// NordLabScenario.submit() threw inside the .NET wrapper on the UI thread and
// took Archicad down (AC28, 2026-12-13). The shim converts every argument to a
// string in place, and offers window.NordLabScenarioReady: a promise of a small
// API that waits for the bridge (it is registered after the page starts) and
// parses the JSON answers.
const char*	kBridgeShim = R"NLSHIM(<script id="nordlab-bridge">
(function () {
  var toArg = function (v) {
    if (typeof v === 'string') return v;
    if (v === undefined || v === null) return '';
    try { return typeof v === 'object' ? JSON.stringify(v) : String(v); } catch (e) { return ''; }
  };
  var parse = function (raw, fallback) {
    if (typeof raw !== 'string') return raw === undefined ? fallback : raw;
    try { return JSON.parse(raw); } catch (e) { return raw; }
  };
  // Answers come back as objects/arrays that ALSO turn back into their JSON text:
  // pages that JSON.parse() them and pages that use them directly both work.
  var dual = function (raw) {
    if (typeof raw !== 'string') return raw;
    var v;
    try { v = JSON.parse(raw); } catch (e) { return raw; }
    if (v && typeof v === 'object') {
      try { Object.defineProperty(v, 'toString', { value: function () { return raw; }, enumerable: false }); } catch (e) {}
      return v;
    }
    return raw;
  };
  var wrap = function (bridge) {
    if (!bridge || bridge.__nordlabSafe) return bridge;
    Object.keys(bridge).forEach(function (name) {
      var fn = bridge[name];
      if (typeof fn !== 'function') return;
      var safe = function () {
        try {
          var out = arguments.length ? fn.call(bridge, toArg(arguments[0])) : fn.call(bridge);
          return Promise.resolve(out).then(dual, function (e) { return dual(JSON.stringify({ ok: false, error: String(e) })); });
        } catch (e) { return Promise.resolve(dual(JSON.stringify({ ok: false, error: String(e) }))); }
      };
      try { bridge[name] = safe; } catch (e) {}
    });
    try { bridge.__nordlabSafe = true; } catch (e) {}
    return bridge;
  };
  window.NordLabScenarioReady = new Promise(function (resolve) {
    var started = Date.now();
    (function wait() {
      if (window.NordLabScenario) {
        var b = wrap(window.NordLabScenario);
        resolve({
          raw: b,
          context: function () { return b.context().then(function (r) { return parse(r, {}); }); },
          scenarioId: function () { return b.scenarioId(); },
          submit: function (values) { return b.submit(values).then(function (r) { return parse(r, {}); }); },
          run: function () { return b.run().then(function (r) { return parse(r, {}); }); },
          dryRun: function () { return b.dryRun().then(function (r) { return parse(r, {}); }); },
          cancel: function () { return b.cancel(); },
          poll: function () { return b.poll().then(function (r) { var v = parse(r, []); return Array.isArray(v) ? v : []; }); },
          save: function () { return b.save().then(function (r) { return parse(r, {}); }); },
          reload: function () { return b.reload(); },
          close: function () { return b.close(); }
        });
        return;
      }
      if (Date.now() - started > 15000) { resolve(null); return; }
      setTimeout(wait, 25);
    })();
  });
})();
</script>)NLSHIM";

// The UI kit is prepended inside <head>, so a custom page's own styles can
// override it. Pages without an exact <head> get the style before the mark-up.
GS::UniString	InjectKitCss (const GS::UniString& html, const GS::UniString& css)
{
	if (css.IsEmpty ())
		return html;

	GS::UniString style ("<style id=\"nordlab-ui\">");
	style.Append (css);
	style.Append ("</style>");
	// The bridge shim goes in with the kit, ahead of the page's own scripts.
	style.Append (GS::UniString (kBridgeShim, CC_UTF8));

	// ToLowerCase() was renamed in DevKit 30; SetToLowerCase() exists in every
	// version we build (27, 28, 29, 30), so lower a copy instead.
	GS::UniString	lower = html;
	lower.SetToLowerCase ();
	const GS::UniString	head ("<head>");
	if (lower.Contains (head)) {
		const UIndex at = lower.FindFirst (head) + head.GetLength ();
		GS::UniString result = html;
		result.Insert (at, style);
		return result;
	}

	GS::UniString result = style;
	result.Append (html);
	return result;
}

} // namespace

GS::Guid							NordLabScenarioPalette::guids[NordLabScenarioPalette::SlotCount] = {
	GS::Guid ("{B4444444-4444-4444-8444-444444444441}"),
	GS::Guid ("{B4444444-4444-4444-8444-444444444442}"),
	GS::Guid ("{B4444444-4444-4444-8444-444444444443}"),
	GS::Guid ("{B4444444-4444-4444-8444-444444444444}"),
	GS::Guid ("{B4444444-4444-4444-8444-444444444445}"),
	GS::Guid ("{B4444444-4444-4444-8444-444444444446}"),
	GS::Guid ("{B4444444-4444-4444-8444-444444444447}"),
	GS::Guid ("{B4444444-4444-4444-8444-444444444448}")
};

GS::Ref<NordLabScenarioPalette>	NordLabScenarioPalette::instances[NordLabScenarioPalette::SlotCount];

// --- Construction ------------------------------------------------------------

NordLabScenarioPalette::NordLabScenarioPalette (Int32 slot_)
	: DG::Palette (ACAPI_GetOwnResModule (), kScenarioDialogResId, ACAPI_GetOwnResModule (), guids[slot_])
	, slotIndex (slot_)
	, browser (GetReference (), 1)
{
	Attach (*this);
	// A web page squeezed into a full-width strip under the toolbar is unusable
	// and hard to pull out again: allow docking at the sides only.
	DisableDock (DG_DOCK_HORIZONTAL);
	// Deferred browser work (run/reload/close) runs from PanelIdle, and DG sends
	// idle events only when they are enabled for the dialog.
	EnableIdleEvent (true);
	BeginEventProcessing ();
	RegisterBridge ();
}

NordLabScenarioPalette::~NordLabScenarioPalette ()
{
	EndEventProcessing ();
}

// --- Static API --------------------------------------------------------------

std::string	NordLabScenarioPalette::Open (const std::string& scenarioId, const std::string& contextJson)
{
	if (scenarioId.empty ())
		return "{\"ok\":false,\"error\":\"scenario id is required\"}";

	Int32 slot = -1;
	for (Int32 i = 0; i < SlotCount; ++i) {
		if (instances[i] != nullptr && instances[i]->owner == scenarioId) {
			slot = i;
			break;
		}
	}

	if (slot < 0) {
		for (Int32 i = 0; i < SlotCount; ++i) {
			if (instances[i] != nullptr && !instances[i]->IsVisible ()) {
				slot = i;
				break;
			}
		}
	}

	if (slot < 0) {
		for (Int32 i = 0; i < SlotCount; ++i) {
			if (instances[i] == nullptr || instances[i]->owner.empty ()) {
				slot = i;
				break;
			}
		}
	}

	if (slot < 0)
		return "{\"ok\":false,\"error\":\"all scenario windows are open; close one\"}";

	if (instances[slot] == nullptr)
		instances[slot] = new NordLabScenarioPalette (slot);

	std::string context = contextJson;
	if (context.empty ()) {
		context = ScenarioContextCacheRead (scenarioId);
		if (context.empty ())
			context = ScenarioMinimalContext (scenarioId);
	}

	if (context.empty ())
		return "{\"ok\":false,\"error\":\"scenario context is unavailable\"}";

	instances[slot]->owner = scenarioId;
	instances[slot]->context = context;
	instances[slot]->values = "{}";

	if (!contextJson.empty ())
		ScenarioContextCacheWrite ("{\"id\":\"" + JsonEscape (scenarioId) + "\",\"context\":" + contextJson + "}");

	instances[slot]->LoadIntoBrowser ();
	instances[slot]->Show ();
	// Opened from the chat, the scenario window otherwise stays behind the chat palette.
	instances[slot]->BringToFront ();

	return "{\"ok\":true,\"slot\":" + std::to_string (slot + 1) + "}";
}

void	NordLabScenarioPalette::DeliverEvent (const std::string& scenarioId, const std::string& eventJson)
{
	if (eventJson.empty ())
		return;

	for (Int32 i = 0; i < SlotCount; ++i) {
		if (instances[i] != nullptr && instances[i]->owner == scenarioId) {
			instances[i]->events.push_back (eventJson);
			return;
		}
	}
}

bool	NordLabScenarioPalette::IsOpen (const std::string& scenarioId)
{
	for (Int32 i = 0; i < SlotCount; ++i) {
		if (instances[i] != nullptr && instances[i]->owner == scenarioId && instances[i]->IsVisible ())
			return true;
	}
	return false;
}

void	NordLabScenarioPalette::DestroyAll ()
{
	for (Int32 i = 0; i < SlotCount; ++i)
		instances[i] = nullptr;
}

// --- Instance helpers --------------------------------------------------------

void	NordLabScenarioPalette::LoadIntoBrowser ()
{
	bool		hasUi = false;
	std::string	ui = ScenarioUiContent (owner, &hasUi);

	GS::UniString html = hasUi ? GS::UniString (ui.c_str ()) : LoadHtmlFromResource (kScenarioDataResId);
	if (html.IsEmpty ())
		html = GS::UniString ("<html><body style=\"font-family:Segoe UI\">Scenario page is not available.</body></html>");

	html = InjectKitCss (html, LoadHtmlFromResource (kScenarioUiCssResId));

	// The chat page calls scenario_preview after every edit, and each call lands
	// here. Reloading the same HTML into the CefSharp control again and again is
	// what crashes the browser wrapper, so load only when the page really changed:
	// the context reaches the page through NordLabScenario.context().
	const std::string	htmlUtf8 = NordLabUtf8 (html.ToCStr ().Get ());
	const std::string	hash = std::to_string (std::hash<std::string> {} (htmlUtf8));
	if (!loadedHash.empty () && hash == loadedHash) {
		std::string title = GetJsonString (context, "title", owner);
		if (title.empty ())
			title = PaletteTitle (4);
		SetTitle (GS::UniString (title.c_str (), CC_UTF8));
		return;
	}

	browser.LoadHTML (html);
	loadedHash = hash;

	std::string title = GetJsonString (context, "title", owner);
	if (title.empty ())
		title = PaletteTitle (4);
	SetTitle (GS::UniString (title.c_str (), CC_UTF8));
}

void	NordLabScenarioPalette::RegisterBridge ()
{
	JS::Object*			js = new JS::Object ("NordLabScenario");
	const Int32			slot = slotIndex;

	js->AddItem (new JS::Function ("context", [slot] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		// Fresh language and saved state on every read: the page polls this, so a
		// language switch with the window open redraws it.
		if (instances[slot] != nullptr)
			return new JS::Value (GS::UniString (WithFreshFacts (instances[slot]->context, instances[slot]->owner).c_str ()));
		return new JS::Value (GS::UniString ("{}"));
	}));

	js->AddItem (new JS::Function ("scenarioId", [slot] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		if (instances[slot] != nullptr)
			return new JS::Value (GS::UniString (instances[slot]->owner.c_str ()));
		return new JS::Value (GS::UniString (""));
	}));

	js->AddItem (new JS::Function ("submit", [slot] (GS::Ref<JS::Base> param) -> GS::Ref<JS::Base> {
		const std::string values = JSString (param);
		if (instances[slot] == nullptr)
			return new JS::Value (GS::UniString ("{\"ok\":false,\"error\":\"window is closed\"}"));
		return new JS::Value (GS::UniString (instances[slot]->Submit (values).c_str ()));
	}));

	js->AddItem (new JS::Function ("dryRun", [slot] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		if (instances[slot] == nullptr)
			return new JS::Value (GS::UniString ("{\"started\":false}"));
		instances[slot]->pending.push_back ("dry");
		return new JS::Value (GS::UniString ("{\"started\":true}"));
	}));

	js->AddItem (new JS::Function ("run", [slot] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		if (instances[slot] == nullptr)
			return new JS::Value (GS::UniString ("{\"started\":false}"));
		instances[slot]->pending.push_back ("run");
		return new JS::Value (GS::UniString ("{\"started\":true}"));
	}));

	js->AddItem (new JS::Function ("cancel", [slot] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		if (instances[slot] != nullptr)
			instances[slot]->pending.push_back ("cancel");
		return new JS::Value (GS::UniString ("ok"));
	}));

	js->AddItem (new JS::Function ("close", [slot] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		if (instances[slot] != nullptr)
			instances[slot]->pending.push_back ("hide");
		return new JS::Value (GS::UniString ("ok"));
	}));

	js->AddItem (new JS::Function ("reload", [slot] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		if (instances[slot] != nullptr)
			instances[slot]->pending.push_back ("reload");
		return new JS::Value (GS::UniString ("ok"));
	}));

	js->AddItem (new JS::Function ("save", [slot] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		if (instances[slot] == nullptr)
			return new JS::Value (GS::UniString ("{\"ok\":false,\"error\":\"window is closed\"}"));
		return new JS::Value (GS::UniString (ScenarioSave (instances[slot]->owner).c_str ()));
	}));

	js->AddItem (new JS::Function ("poll", [slot] (GS::Ref<JS::Base>) -> GS::Ref<JS::Base> {
		if (instances[slot] == nullptr)
			return new JS::Value (GS::UniString ("[]"));
		return new JS::Value (GS::UniString (instances[slot]->Poll ().c_str ()));
	}));

	browser.RegisterAsynchJSObject (js);
}

std::string	NordLabScenarioPalette::Submit (const std::string& valuesJson)
{
	if (valuesJson.empty () || valuesJson[0] != '{')
		return "{\"ok\":false,\"error\":\"values must be a JSON object\"}";

	values = valuesJson;

	const std::string projectKey = GetJsonString (context, "projectKey", "untitled");
	const std::string payload = "{\"id\":\"" + JsonEscape (owner) + "\""
								",\"projectKey\":\"" + JsonEscape (projectKey) + "\""
								",\"values\":" + valuesJson + "}";
	return ScenarioValuesSave (payload);
}

std::string	NordLabScenarioPalette::RequestRun (bool dryRun)
{
	// Running starts from the panel idle, not from inside the JS binding: calling
	// into another browser (or reloading this one) while CefSharp is executing a
	// callback re-enters its window procedure and used to crash Archicad.
	pending.push_back (dryRun ? "dry" : "run");
	return "{\"started\":true}";
}

void	NordLabScenarioPalette::DoRequestRun (bool dryRun)
{
	// The scenario runs inside the chat page, so the Application palette must be
	// open. Open it ourselves when it is not, then retry from the next idle: the
	// page needs a moment to load and define window.NordLabScenarioRun.
	if (!NordLabPalette::HasInstance (NordLabPalette::Application)) {
		NordLabPalette::CreateInstance (NordLabPalette::Application);
		NordLabPalette::ShowKind (NordLabPalette::Application);
	}

	if (!NordLabPalette::HasInstance (NordLabPalette::Application)) {
		events.push_back ("{\"type\":\"error\",\"text\":\"Cannot open the chat palette; open it from the menu and try again.\"}");
		return;
	}

	if (runRetries++ > 60) {
		runRetries = 0;
		events.push_back ("{\"type\":\"error\",\"text\":\"The chat page did not load; open the Application palette by hand and try again.\"}");
		return;
	}

	const std::string valuesJson = (values.empty () || values[0] != '{') ? std::string ("{}") : values;
	const std::string request = "{\"id\":\"" + JsonEscape (owner) + "\""
								",\"values\":" + valuesJson +
								",\"dry\":" + (dryRun ? "true" : "false") + "}";

	const GS::UniString js = GS::UniString ("window.NordLabScenarioRun && window.NordLabScenarioRun (")
							 + GS::UniString (request.c_str ()) + GS::UniString (")");
	if (!NordLabPalette::GetInstance (NordLabPalette::Application).ExecuteScript (js)) {
		pending.push_back (dryRun ? "dry" : "run");
		return;
	}

	runRetries = 0;
}

void	NordLabScenarioPalette::DoCancel ()
{
	if (NordLabPalette::HasInstance (NordLabPalette::Application))
		NordLabPalette::GetInstance (NordLabPalette::Application).ExecuteScript (
			GS::UniString ("window.NordLabScenarioCancel && window.NordLabScenarioCancel ()"));
}

void	NordLabScenarioPalette::ProcessPending ()
{
	if (pending.empty ())
		return;

	std::vector<std::string> actions;
	actions.swap (pending);

	for (const std::string& action : actions) {
		if (action == "reload") {
			loadedHash.clear ();		// the Reload button really reloads the page
			LoadIntoBrowser ();
		}
		else if (action == "hide")
			Hide ();
		else if (action == "run")
			DoRequestRun (false);
		else if (action == "dry")
			DoRequestRun (true);
		else if (action == "cancel")
			DoCancel ();
	}
}

void	NordLabScenarioPalette::PanelIdle (const DG::PanelIdleEvent&)
{
	ProcessPending ();
}

std::string	NordLabScenarioPalette::Poll ()
{
	std::string out = "[";
	for (size_t i = 0; i < events.size (); ++i) {
		if (i > 0)
			out += ",";
		out += events[i];
	}
	out += "]";
	events.clear ();
	return out;
}

// --- Panel callbacks ---------------------------------------------------------

void	NordLabScenarioPalette::PanelCloseRequested (const DG::PanelCloseRequestEvent&, bool* accepted)
{
	Hide ();
	*accepted = true;
}

void	NordLabScenarioPalette::PanelResized (const DG::PanelResizeEvent& ev)
{
	BeginMoveResizeItems ();
	browser.Resize (ev.GetHorizontalChange (), ev.GetVerticalChange ());
	EndMoveResizeItems ();
}

// --- Palette registration ----------------------------------------------------

Int32	NordLabScenarioPalette::GetSlotOfPaletteId (Int32 paletteId)
{
	for (Int32 i = 0; i < SlotCount; ++i) {
		if (paletteId == (Int32) GS::CalculateHashValue (guids[i]))
			return i;
	}
	return -1;
}

GSErrCode __ACENV_CALL	NordLabScenarioPalette::PaletteControlCallBack (Int32 paletteId,
																		 API_PaletteMessageID messageID,
																		 GS::IntPtr param)
{
	const Int32 slot = GetSlotOfPaletteId (paletteId);
	if (slot < 0)
		return NoError;

	switch (messageID) {
		case APIPalMsg_OpenPalette:
			if (instances[slot] != nullptr)
				instances[slot]->Show ();
			break;

		case APIPalMsg_ClosePalette:
			if (instances[slot] != nullptr) {
				instances[slot]->hiddenByForcedHideBegin = false;
				instances[slot]->Hide ();
			}
			break;

		case APIPalMsg_HidePalette_Begin:
			if (instances[slot] != nullptr) {
				instances[slot]->hiddenByForcedHideBegin = instances[slot]->IsVisible ();
				if (instances[slot]->hiddenByForcedHideBegin)
					instances[slot]->Hide ();
			}
			break;

		case APIPalMsg_HidePalette_End:
			if (instances[slot] != nullptr) {
				if (instances[slot]->hiddenByForcedHideBegin)
					instances[slot]->Show ();
				instances[slot]->hiddenByForcedHideBegin = false;
			}
			break;

		case APIPalMsg_IsPaletteVisible:
			*(reinterpret_cast<bool*> (param)) = instances[slot] != nullptr && instances[slot]->IsVisible ();
			break;

		default:
			break;
	}

	return NoError;
}

GSErrCode	NordLabScenarioPalette::RegisterPaletteControlCallBack ()
{
	GSErrCode		err = NoError;
	const GSFlags	paletteMask = API_PalEnabled_FloorPlan + API_PalEnabled_Section + API_PalEnabled_Elevation +
								API_PalEnabled_InteriorElevation + API_PalEnabled_3D + API_PalEnabled_Detail +
								API_PalEnabled_Worksheet + API_PalEnabled_Layout + API_PalEnabled_DocumentFrom3D;

	for (Int32 i = 0; i < SlotCount; ++i) {
		err |= ACAPI_RegisterModelessWindow (GS::CalculateHashValue (guids[i]),
											 PaletteControlCallBack,
											 paletteMask,
											 GSGuid2APIGuid (guids[i]));
	}
	return err;
}
