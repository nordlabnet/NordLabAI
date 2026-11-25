// *****************************************************************************
// NordLabAI - one root folder for AI and scenarios
//
// The add-on may read the whole root and write only into:
//   <root>\scenarios\   scenario packages ("plugins")
//   <root>\data\out\    results (CSV)
//   <root>\data\tmp\    cache, drafts, audit
//   <root>\trash\       deleted entries (never physically removed here)
//   <root>\data\in\attachments\   files the user attached to a dialog (PickDocument)
// <root>\data\in\ is read-only for the add-on and the AI.
// *****************************************************************************

#ifndef NORDLABFILES_HPP
#define NORDLABFILES_HPP

#include <string>

namespace nordlab {

// Creates the root and its subfolders if needed. Returns a status JSON:
// {"ok":true,"root":"...","serviceDir":"...","writable":true,
//  "folders":{"scenarios":true,"in":true,"out":true,"tmp":true,"trash":true}}
std::string	EnsureRoot ();

// Entries of a folder inside the root (root-relative path, "" = root):
// {"path":"...","entries":[{"name","dir","size","ext"}]}
std::string	ListDir (const std::string& relPath);

// Resolves a root-relative path to an absolute UTF-8 path for reading.
// Refuses anything outside the root.
bool		ResolveReadPath (const std::string& relPath, std::string* absolutePath, std::string* error);

// Appends one line to data\tmp\audit.jsonl (op, path, detail).
void		AuditEvent (const std::string& op, const std::string& path, const std::string& detail);

// Creates a folder inside scenarios/, data/out/ or data/tmp/.
std::string	MakeDir (const std::string& relPath);

// Moves a file or folder into <root>\trash\<YYYY-MM-DD>\<relative path>.
std::string	TrashEntry (const std::string& relPath);

// Writes a CSV file into data/out/ (or data/tmp/ for drafts).
// Payload: {"path":"data/out/x.csv","csv":"..."} - the CSV text is already
// escaped and delimited by the page; BOM is added here when the setting is on.
std::string	WriteCsv (const std::string& payloadJson);

// Opens a folder in Explorer. which: root | in | out | tmp | scenarios | trash.
std::string	OpenFolder (const std::string& which);

// Copies the settings file to a user-chosen location / reads it back.
std::string	ExportSettings ();
std::string	ImportSettings ();

// Opens the file picker and copies the chosen file into
// <root>\data\in\attachments\<dialog-or-inbox>\ with a unique name, so the
// dialog can reference it and the model can read it (ReadDocument).
// Payload: {"dialog":"<dialog id>","title":"..."}.
// Response: {"ok":true,"name","path","bytes","ext"} | {"ok":false,"cancelled":true} | {"ok":false,"error"}.
std::string	PickDocument (const std::string& payloadJson);

// Checks the folder contract in the real root: creates a CSV, lists it,
// proves that data/in and paths outside the root are refused, moves test
// entries to trash. Returns {"ok":true,"passed":N,"failed":N,"cases":[...]}.
std::string	SelfTest ();

} // namespace nordlab

#endif // NORDLABFILES_HPP
