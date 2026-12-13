// *****************************************************************************
// NordLabAI - license check in front of every engine command
//
// Archicad's JSON API (127.0.0.1:19723) is how both the palette and the MCP
// server (Claude, Cursor, Codex, ...) reach the embedded engine, so wrapping
// each registered command is the one place that covers them all. Without a
// license or a running trial a command answers with an error that tells the
// user, and the AI reading it, where to activate.
// *****************************************************************************

#include "APIEnvir.h"
#include "ACAPinc.h"
#include "CommandBase.hpp"		// vendor/tapir: CreateErrorResponse
#include "NordLabLicense.hpp"

#include <cstring>

namespace {

// Commands an MCP client uses to see that NordLabAI is there at all. They work
// without a license so the client can report the license message properly.
bool	IsFreeCommand (const GS::String& name)
{
	return name == "GetAddOnVersion" || name == "GetCommands";
}

class LicensedCommand : public API_AddOnCommand
{
public:
	explicit LicensedCommand (GS::Owner<API_AddOnCommand> command) :
		mCommand (std::move (command)),
		mFree (IsFreeCommand (mCommand->GetName ()))
	{
	}

	virtual GS::String GetName () const override { return mCommand->GetName (); }
	virtual GS::String GetNamespace () const override { return mCommand->GetNamespace (); }
	virtual GS::Optional<GS::UniString> GetSchemaDefinitions () const override { return mCommand->GetSchemaDefinitions (); }
	virtual GS::Optional<GS::UniString> GetInputParametersSchema () const override { return mCommand->GetInputParametersSchema (); }
	virtual GS::Optional<GS::UniString> GetResponseSchema () const override { return mCommand->GetResponseSchema (); }
	virtual API_AddOnCommandExecutionPolicy GetExecutionPolicy () const override { return mCommand->GetExecutionPolicy (); }
#ifdef ServerMainVers_2600
	virtual bool IsProcessWindowVisible () const override { return mCommand->IsProcessWindowVisible (); }
#endif
	virtual void OnResponseValidationFailed (const GS::ObjectState& response) const override { mCommand->OnResponseValidationFailed (response); }

	virtual GS::ObjectState Execute (const GS::ObjectState& parameters, GS::ProcessControl& processControl) const override
	{
		if (!mFree && !nordlab::LicenseAllowsUse ())
			return CreateErrorResponse (APIERR_REFUSEDCMD, GS::UniString (nordlab::LicenseRefusalText ().c_str (), CC_UTF8));
		return mCommand->Execute (parameters, processControl);
	}

private:
	GS::Owner<API_AddOnCommand>	mCommand;
	bool						mFree;
};

} // namespace

// Used by the generated src/NordLabTapirEngine.cpp instead of installing the command directly.
// Not a template, so it is compiled once (see the C1128 note in vendor/tapir CommandBase.hpp).
GSErrCode	NordLabInstallLicensedCommand (GS::Owner<API_AddOnCommand> command)
{
	return ACAPI_AddOnAddOnCommunication_InstallAddOnCommandHandler (GS::NewOwned<LicensedCommand> (std::move (command)));
}
