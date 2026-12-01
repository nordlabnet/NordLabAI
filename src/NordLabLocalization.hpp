// *****************************************************************************
// NordLabAI - Archicad language detection and native menu localization
//
// The Archicad menu follows the running Archicad UI language for the languages
// we ship (EN/DE/ES/RU); every other language falls back to English. The web
// palette language is still chosen in Settings.
// *****************************************************************************

#ifndef NORDLABLOCALIZATION_HPP
#define NORDLABLOCALIZATION_HPP

#include <string>

namespace nordlab {

// Called from CheckEnvironment with serverInfo.language ("INT", "RUS", ...).
void		SetArchicadLanguage (const std::string& code);

// Detected UI language: 0 = EN, 1 = DE, 2 = ES, 3 = RU (everything else is EN).
// The palette uses it to pick the embedded help page for the same language.
int			LanguageIndex ();

// UTF-8 add-on name/description for the Add-On Manager.
std::string	AddOnName ();
std::string	AddOnDescription ();

// UTF-8 palette title: 0 = Application, 1 = Settings, 2 = Scenarios.
std::string	PaletteTitle (int kind);

// Rewrites the three Archicad menu items for the detected language.
void		ApplyMenuTexts ();

} // namespace nordlab

#endif // NORDLABLOCALIZATION_HPP
