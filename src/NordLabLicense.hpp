// *****************************************************************************
// NordLabAI - commercial license: activation, trial and the check before use
//
// A license is a signed file (%APPDATA%\NordLabAI\license.json) that the license
// server issues for one machine. The add-on checks the ECDSA P-256 signature
// with the public key in NordLabLicenseKey.h through the Windows CNG, so after
// activation it works without internet for good.
//
// Without a license file the add-on asks the server for a 14-day trial on its
// own, the first time it starts. When the server cannot be reached the trial
// runs locally, so nobody is ever stopped at the door by a network problem.
//
// What needs a license or a running trial: the chat (own API key) and every
// command of the built-in engine (the palette and the MCP server for Claude,
// Cursor, Codex... both go through it). Archicad itself, the user's projects
// and the Settings, Help and License pages always keep working.
// *****************************************************************************

#ifndef NORDLABLICENSE_HPP
#define NORDLABLICENSE_HPP

#include <string>

namespace nordlab {

// Called from Initialize: loads the license, starts the automatic trial on the
// first run, activates a key the installer left (MSI property LICENSEKEY) and
// re-checks a license with the server every 30 days. Never blocks.
void		LicenseStartup ();

// True while a license or an unexpired trial covers this machine. Cheap: safe to
// call for every engine command.
bool		LicenseAllowsUse ();

// One sentence for refusals (chat and engine), in the Archicad language.
std::string	LicenseRefusalText ();

// State for the License page and the chat banner:
// {"state":"licensed|trial|trialExpired|none","edition","seats","key" (masked),"email",
//  "expires","daysLeft","localTrial","serverConfigured","machine","lastError","buyUrl","keyId"}
std::string	LicenseStatusJson ();

// License page actions on a worker thread, polled with PollLicenseAction:
//   {"action":"activate","key":"NLAI-..."} | {"action":"deactivate"} | {"action":"trial"} |
//   {"action":"validate"}
// The result is {"ok":true,"status":{...}} or {"ok":false,"error":"code","message":"...",...}.
void		StartLicenseAction (const std::string& requestId, const std::string& payloadJson);
std::string	PollLicenseAction (const std::string& requestId);

// Offline activation: the code the user pastes on the website, and the license
// file text the website gives back. Import returns the same result object.
std::string	LicenseRequestCode (const std::string& key);
std::string	LicenseImport (const std::string& fileText);

} // namespace nordlab

#endif // NORDLABLICENSE_HPP
