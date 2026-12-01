// *****************************************************************************
// NordLabAI - Archicad language detection and native menu localization
// *****************************************************************************

#include "APIEnvir.h"
#include "ACAPinc.h"
#include "NordLabLocalization.hpp"
#include "NordLabDiag.hpp"

#include <algorithm>
#include <cctype>
#include <string>

namespace nordlab {

namespace {

const short kMenuResId = 32500;

std::string	g_archicadLanguage;

enum class Lang { En, De, Es, Ru };

std::string	UpperAscii (const std::string& s)
{
	std::string out = s;
	for (char& c : out)
		c = (char) std::toupper ((unsigned char) c);
	return out;
}

Lang	MenuLanguage ()
{
	const std::string code = UpperAscii (g_archicadLanguage);

	if (code.find ("RUS") == 0 || code == "RU")
		return Lang::Ru;
	if (code.find ("GER") == 0 || code.find ("DEU") == 0 || code == "DE" || code == "DEU")
		return Lang::De;
	if (code.find ("ESP") == 0 || code.find ("SPA") == 0 || code.find ("ESN") == 0 || code == "ES")
		return Lang::Es;
	return Lang::En;
}

// Index order: EN, DE, ES, RU.
template <typename T, size_t N>
const T&	Pick (const T (&values)[N])
{
	switch (MenuLanguage ()) {
		case Lang::De:	return values[1];
		case Lang::Es:	return values[2];
		case Lang::Ru:	return values[3];
		default:		return values[0];
	}
}

const char*	kAddOnName[] = {
	"NordLab AI",
	"NordLab AI",
	"NordLab AI",
	"NordLab AI"
};

const char*	kAddOnDescription[] = {
	"AI scenarios and commands for Archicad",
	"KI-Szenarien und Befehle für Archicad",
	"Escenarios y comandos de IA para Archicad",
	"ИИ-сценарии и команды для Archicad"
};

const char*	kMenuApplication[] = { "Application", "Anwendung", "Aplicación", "Приложение" };
const char*	kMenuSettings[]    = { "Settings", "Einstellungen", "Ajustes", "Настройки" };
const char*	kMenuScenarios[]   = { "Scenarios", "Szenarien", "Escenarios", "Сценарии" };
const char*	kMenuHelp[]        = { "Help", "Hilfe", "Ayuda", "Помощь" };

const char*	kTitleApplication[] = {
	"NordLabAI - Application",
	"NordLabAI - Anwendung",
	"NordLabAI - Aplicación",
	"NordLabAI — Приложение"
};
const char*	kTitleSettings[] = {
	"NordLabAI - Settings",
	"NordLabAI - Einstellungen",
	"NordLabAI - Ajustes",
	"NordLabAI — Настройки"
};
const char*	kTitleScenarios[] = {
	"NordLabAI - Scenarios",
	"NordLabAI - Szenarien",
	"NordLabAI - Escenarios",
	"NordLabAI — Сценарии"
};
const char*	kTitleScenario[] = {
	"NordLabAI - Scenario",
	"NordLabAI - Szenario",
	"NordLabAI - Escenario",
	"NordLabAI — Сценарий"
};
const char*	kTitleHelp[] = {
	"NordLabAI - Help",
	"NordLabAI - Hilfe",
	"NordLabAI - Ayuda",
	"NordLabAI — Помощь"
};

GS::UniString	Utf8 (const char* text)
{
	return GS::UniString (text, CC_UTF8);
}

} // namespace

void	SetArchicadLanguage (const std::string& code)
{
	g_archicadLanguage = code;
}

int	LanguageIndex ()
{
	return (int) MenuLanguage ();
}

std::string	AddOnName ()
{
	return Pick (kAddOnName);
}

std::string	AddOnDescription ()
{
	return Pick (kAddOnDescription);
}

std::string	PaletteTitle (int kind)
{
	switch (kind) {
		case 1:		return Pick (kTitleSettings);
		case 2:		return Pick (kTitleScenarios);
		case 3:		return Pick (kTitleHelp);
		case 4:		return Pick (kTitleScenario);
		default:	return Pick (kTitleApplication);
	}
}

void	ApplyMenuTexts ()
{
	API_MenuItemRef	ref;
	BNZeroMemory (&ref, sizeof (ref));
	ref.menuResID = kMenuResId;

	const char* items[] = {
		Pick (kMenuApplication),
		Pick (kMenuSettings),
		Pick (kMenuScenarios),
		Pick (kMenuHelp)
	};

	for (short i = 0; i < 4; ++i) {
		ref.itemIndex = (short) (i + 1);
		GS::UniString text = Utf8 (items[i]);
		const GSErrCode err = ACAPI_MenuItem_SetMenuItemText (&ref, nullptr, &text);
		Log ("menu text " + std::to_string (i + 1) + " err=" + std::to_string (err));
	}

	// Control probe: an index that cannot exist must fail. If it returns NoError
	// too, the setter is permissive and tells us nothing about the item count.
	for (short probeIndex = 5; probeIndex <= 7; ++probeIndex) {
		ref.itemIndex = probeIndex;
		GS::UniString probe ("probe");
		Log ("menu text " + std::to_string (probeIndex) + " err=" +
			 std::to_string (ACAPI_MenuItem_SetMenuItemText (&ref, nullptr, &probe)));
	}
}

} // namespace nordlab
