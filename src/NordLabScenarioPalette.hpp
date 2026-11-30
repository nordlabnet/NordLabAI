// *****************************************************************************
// NordLabAI - scenario palette (parameters / run / log)
//
// One palette resource (GDLG 32503, DATA 103 template) and 8 GUID slots, so
// several scenarios can be open at once. Windows are created lazily; a scenario
// keeps its slot while open.
// *****************************************************************************

#ifndef NORDLABSCENARIOPALETTE_HPP
#define NORDLABSCENARIOPALETTE_HPP

#include "APIEnvir.h"
#include "ACAPinc.h"		// also includes APIdefs.h
#include "NordLabCompat.hpp"
#include "DGModule.hpp"
#include "DGBrowser.hpp"

#include <string>
#include <vector>

class NordLabScenarioPalette final : public DG::Palette,
									 public DG::PanelObserver
{
public:
	static constexpr Int32 SlotCount = 8;

	static GSErrCode	RegisterPaletteControlCallBack ();

	// Opens the scenario in a free slot (or its existing slot). contextJson is
	// the palette context built by the chat page; when empty, the cached context
	// is used, then a minimal one.
	static std::string	Open (const std::string& scenarioId, const std::string& contextJson);

	// Event from the chat page: {"id","eventJson"}; delivered to the palette's poll().
	static void			DeliverEvent (const std::string& scenarioId, const std::string& eventJson);

	static bool			IsOpen (const std::string& scenarioId);

	static void			DestroyAll ();

	virtual ~NordLabScenarioPalette ();

private:
	explicit NordLabScenarioPalette (Int32 slotIndex);

	void		LoadIntoBrowser ();
	void		RegisterBridge ();
	void		ProcessPending ();
	void		DoRequestRun (bool dryRun);
	void		DoCancel ();

	std::string	Context () const { return context; }
	std::string	Submit (const std::string& valuesJson);
	std::string	RequestRun (bool dryRun);
	std::string	Poll ();

	Int32						slotIndex;
	DG::Browser					browser;
	std::string					owner;		// scenario id shown in this slot
	std::string					context;	// palette context JSON
	std::string					values;		// last submitted values JSON
	std::vector<std::string>	events;		// queued run events (JSON objects)
	std::vector<std::string>	pending;	// actions deferred out of the JS callback
	std::string					loadedHash;	// hash of the HTML currently in the browser
	int							runRetries = 0;	// wait for the chat page to come up
	bool						hiddenByForcedHideBegin = false;

	virtual void	PanelCloseRequested (const DG::PanelCloseRequestEvent& ev, bool* accepted) override;
	virtual void	PanelResized (const DG::PanelResizeEvent& ev) override;
	virtual void	PanelIdle (const DG::PanelIdleEvent& ev) override;

	static GSErrCode __ACENV_CALL	PaletteControlCallBack (Int32 paletteId, API_PaletteMessageID messageID, GS::IntPtr param);
	static Int32	GetSlotOfPaletteId (Int32 paletteId);

	static GS::Guid							guids[SlotCount];
	static GS::Ref<NordLabScenarioPalette>	instances[SlotCount];
};

#endif // NORDLABSCENARIOPALETTE_HPP
