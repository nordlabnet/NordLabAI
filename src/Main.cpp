// *****************************************************************************
// NordLabAI - entry point
// Menu: NordLabAI -> Application | Settings | Commands
// *****************************************************************************

#include	"APIEnvir.h"
#include	"ACAPinc.h"		// also includes APIdefs.h
#include	"NordLabCompat.hpp"
#include	"NordLabDiag.hpp"
#include	"NordLabPalette.hpp"
#include	"NordLabScenarioPalette.hpp"
#include	"NordLabLocalization.hpp"
#include	"NordLabSecrets.hpp"
#include	"NordLabLicense.hpp"

// Registers the embedded Tapir command engine (vendor/tapir) with Archicad's JSON API.
GSErrCode	NordLabRegisterTapirCommands ();
void		NordLabReleaseTapirEngine ();

// -----------------------------------------------------------------------------
// MenuCommandHandler
// -----------------------------------------------------------------------------

static GSErrCode __ACENV_CALL	MenuCommandHandler (const API_MenuParams* menuParams)
{
	if (menuParams->menuItemRef.menuResID != NordLabMenuResId)
		return NoError;

	switch (menuParams->menuItemRef.itemIndex) {
		case 1:		NordLabPalette::ShowOrHide (NordLabPalette::Application);	break;
		case 2:		NordLabPalette::ShowOrHide (NordLabPalette::Settings);		break;
		case 3:		NordLabPalette::ShowOrHide (NordLabPalette::Commands);		break;
		case 4:		NordLabPalette::ShowOrHide (NordLabPalette::Help);			break;
		default:	break;
	}

	return NoError;
}

// -----------------------------------------------------------------------------
// Project event handler
// -----------------------------------------------------------------------------

static GSErrCode __ACENV_CALL	NotificationHandler (API_NotifyEventID notifID, Int32 /*param*/)
{
	switch (notifID) {
		case APINotify_Quit:
			NordLabScenarioPalette::DestroyAll ();
			NordLabPalette::DestroyAll ();
			break;
		default:
			break;
	}

	return NoError;
}

// =============================================================================
// Required functions
// =============================================================================

API_AddonType	__ACDLL_CALL	CheckEnvironment (API_EnvirParams* envir)
{
	const std::string archicadLanguage = NordLabUtf8 (envir->serverInfo.language.ToCStr ().Get ());
	nordlab::SetArchicadLanguage (archicadLanguage);

	const std::string addOnName = nordlab::AddOnName ();
	const std::string addOnDescription = nordlab::AddOnDescription ();

	if (!addOnName.empty ())
		envir->addOnInfo.name = GS::UniString (addOnName.c_str (), CC_UTF8);
	else
		RSGetIndString (&envir->addOnInfo.name, 32000, 1, ACAPI_GetOwnResModule ());

	if (!addOnDescription.empty ())
		envir->addOnInfo.description = GS::UniString (addOnDescription.c_str (), CC_UTF8);
	else
		RSGetIndString (&envir->addOnInfo.description, 32000, 2, ACAPI_GetOwnResModule ());

	return APIAddon_Preload;
}

GSErrCode	__ACDLL_CALL	RegisterInterface (void)
{
	GSErrCode err = ACAPI_MenuItem_RegisterMenu (NordLabMenuResId, 0, MenuCode_UserDef, MenuFlag_Default);
	nordlab::Log (std::string ("build ") + __DATE__ + " " + __TIME__ +
				  " | registerMenu err=" + std::to_string (err));
	if (DBERROR (err != NoError))
		return err;

	return NoError;
}

GSErrCode	__ACENV_CALL	Initialize (void)
{
	GSErrCode err = ACAPI_MenuItem_InstallMenuHandler (NordLabMenuResId, MenuCommandHandler);
	nordlab::Log ("installMenuHandler err=" + std::to_string (err));
	if (DBERROR (err != NoError))
		return err;

	nordlab::ApplyMenuTexts ();

	// Keys that older versions wrote into settings.json move to the Windows
	// Credential Manager before anything reads them.
	nordlab::MigrateStoredSecrets ();

	// Loads the license, starts the trial on the first run, activates a key the
	// installer left. Network work runs on a worker thread.
	nordlab::LicenseStartup ();

	err = ACAPI_ProjectOperation_CatchProjectEvent (APINotify_Quit, NotificationHandler);
	nordlab::Log ("catchQuit err=" + std::to_string (err));
	if (DBERROR (err != NoError))
		return err;

	err = ACAPI_Notification_CatchSelectionChange (NordLabPalette::SelectionChangeHandler);
	nordlab::Log ("selectionHandler err=" + std::to_string (err));
	if (DBERROR (err != NoError))
		return err;

	err = NordLabPalette::RegisterPaletteControlCallBack ();
	nordlab::Log ("palettes err=" + std::to_string (err));
	if (DBERROR (err != NoError))
		return err;

	err = NordLabScenarioPalette::RegisterPaletteControlCallBack ();
	if (DBERROR (err != NoError))
		return err;

	const GSErrCode engineErr = NordLabRegisterTapirCommands ();
	nordlab::Log ("engine err=" + std::to_string (engineErr));

	return NoError;
}

GSErrCode	__ACENV_CALL	FreeData (void)
{
	NordLabScenarioPalette::DestroyAll ();
	NordLabPalette::DestroyAll ();
	NordLabReleaseTapirEngine ();
	return NoError;
}
