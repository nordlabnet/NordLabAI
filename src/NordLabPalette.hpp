// *****************************************************************************
// NordLabAI - HTML palettes (Application / Settings / Commands)
// *****************************************************************************

#ifndef NORDLABPALETTE_HPP
#define NORDLABPALETTE_HPP

#include "APIEnvir.h"
#include "ACAPinc.h"		// also includes APIdefs.h
#include "NordLabCompat.hpp"
#include "DGModule.hpp"
#include "DGBrowser.hpp"
#include "NordLabIdentity.h"

#define NordLabMenuResId	32500

// --- Class declaration: NordLabPalette ---------------------------------------

class NordLabPalette final : public DG::Palette,
							 public DG::PanelObserver
{
public:
	enum Kind {
		Application = 0,
		Settings    = 1,
		Commands    = 2,
		Help        = 3,
		KindCount   = 4
	};

	// Resource ids and palette GUIDs are public: the resource compiler callback
	// maps a palette id back to its kind from outside the class.
	static const short		kDialogResIds[KindCount];
	static const short		kDataResIds[KindCount];
	static const GS::Guid	kGuids[KindCount];

protected:
	enum {
		BrowserId = 1
	};

	static GS::Ref<NordLabPalette>	instances[KindCount];

	Kind		kind;
	DG::Browser	browser;

	void InitBrowserControl ();
	void RegisterBridge ();

	virtual void PanelResized (const DG::PanelResizeEvent& ev) override;
	virtual void PanelCloseRequested (const DG::PanelCloseRequestEvent& ev, bool* accepted) override;

	static GSErrCode __ACENV_CALL	PaletteControlCallBack (Int32 paletteId, API_PaletteMessageID messageID, GS::IntPtr param);

	NordLabPalette (Kind kind);

public:
	virtual ~NordLabPalette ();

	static bool				HasInstance (Kind kind);
	static void				CreateInstance (Kind kind);
	static NordLabPalette&	GetInstance (Kind kind);
	static void				DestroyInstance (Kind kind);
	static void				DestroyAll ();

	static void				ShowOrHide (Kind kind);
	static void				ShowKind (Kind kind);

	// Push JavaScript into the palette page (used to hand a scenario run request
	// from the scenario palette to the chat page). False when the page is not ready.
	bool					ExecuteScript (const GS::UniString& js);

	static GSErrCode				RegisterPaletteControlCallBack ();
	static GSErrCode __ACENV_CALL	SelectionChangeHandler (const API_Neig*);
};

#endif // NORDLABPALETTE_HPP
