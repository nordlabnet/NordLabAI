// *****************************************************************************
// NordLabAI - access to the Tapir command catalog shipped next to the .apx
// *****************************************************************************

#ifndef NORDLABCATALOG_HPP
#define NORDLABCATALOG_HPP

#include <string>

namespace nordlab {

// Folder of the loaded .apx (falls back to the data folder).
std::string	ModuleDir ();

// Contents of catalog/index.json, or empty string when the catalog is missing.
std::string	CatalogIndex ();

// Contents of catalog/meta.json.
std::string	CatalogMeta ();

// Contents of catalog/glossary.json — the multilingual thesaurus.
std::string	CatalogGlossary ();

// One command file: catalog/commands/<name>.json.
// The name is sanitized to [A-Za-z0-9_] so the bridge cannot escape the folder.
std::string	CatalogCommand (const std::string& name);

// Diagnostic: where the catalog was looked up and whether it was found.
std::string	CatalogStatus ();

} // namespace nordlab

#endif // NORDLABCATALOG_HPP
