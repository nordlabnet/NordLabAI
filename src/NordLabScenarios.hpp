// *****************************************************************************
// NordLabAI - scenario packages ("plugins")
//
// <root>\scenarios\<id>\scenario.json   manifest: title, params, design, steps
// <root>\scenarios\<id>\ui.html         optional custom palette UI
// <root>\scenarios\<id>\versions\...    snapshots made by "Save"
//
// Values are remembered per project in data\tmp\values\<id>.json.
// *****************************************************************************

#ifndef NORDLABSCENARIOS_HPP
#define NORDLABSCENARIOS_HPP

#include <string>

namespace nordlab {

// [{"id","title","description","status","effects","aiSteps","ui","params","steps"}]
std::string	ScenarioList ();

// {"ok":true,"id":"...","scenario":{...}} or {"ok":false,"error":"..."}
std::string	ScenarioRead (const std::string& id);
// "saved" or "draft" from scenario.json on disk; empty when there is no file.
std::string	ScenarioStatus (const std::string& id);

// Payload is the manifest itself or {"scenario":{...}}. Writes scenario.json
// as a draft (status is kept when already set).
std::string	ScenarioWrite (const std::string& payloadJson);

// Payload: {"id":"...","html":"..."} - the optional custom palette page.
std::string	ScenarioUiWrite (const std::string& payloadJson);

// Deletes the scenario package by moving it to <root>\trash\<date>\scenarios\<id>,
// so a mistaken delete stays recoverable. Returns {"ok":true,"id","trash"}.
std::string	DeleteScenario (const std::string& id);

// Marks the scenario as saved and copies scenario.json/ui.html to versions\<stamp>\.
std::string	ScenarioSave (const std::string& id);

// Payload: {"id":"...","projectKey":"..."} -> values object for that project.
std::string	ScenarioValuesLoad (const std::string& payloadJson);

// Payload: {"id":"...","projectKey":"...","values":{...}}
std::string	ScenarioValuesSave (const std::string& payloadJson);

// Cached palette context (scenario + values + project + lists), so the
// Commands palette can open a scenario without the chat page.
std::string	ScenarioContextCacheRead (const std::string& id);
std::string	ScenarioContextCacheWrite (const std::string& payloadJson);	// {"id","context"}

// Minimal palette context for a scenario opened without the chat page:
// its manifest plus empty values/lists.
std::string	ScenarioMinimalContext (const std::string& id);

// Custom UI page of a scenario; hasUi is set when ui.html exists.
std::string	ScenarioUiContent (const std::string& id, bool* hasUi);

} // namespace nordlab

#endif // NORDLABSCENARIOS_HPP
