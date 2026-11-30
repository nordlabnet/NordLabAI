// *****************************************************************************
// NordLabAI - startup diagnostics
//
// Writes a small log next to the user's temp folder so a headless check can
// tell whether the new add-on build really loaded, whether the menu resource
// was accepted and whether the help palette registered. Nothing here touches
// the project or the model.
// *****************************************************************************

#ifndef NORDLABDIAG_HPP
#define NORDLABDIAG_HPP

#include <string>

namespace nordlab {

void	Log (const std::string& line);

} // namespace nordlab

#endif // NORDLABDIAG_HPP
