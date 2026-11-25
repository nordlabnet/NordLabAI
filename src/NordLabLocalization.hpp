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

// UTF-8 add-on name/description for the Add-On Manager.
std::string	AddOnName ();
std::string	AddOnDescription ();

// UTF-8 palette title: 0 = Application, 1 = Settings, 2 = Scenarios.
std::string	PaletteTitle (int kind);

// Rewrites the three Archicad menu items for the detected language.
void		ApplyMenuTexts ();

} // namespace nordlab

#endif // NORDLABLOCALIZATION_HPP
