// *****************************************************************************
// NordLabAI - workspaces and dialog history
//
// A workspace is an ordinary folder the user owns. The add-on writes only
// inside  <workspace>/.nordlab/dialogs/<id>.jsonl  - never anywhere else.
// *****************************************************************************

#ifndef NORDLABWORKSPACE_HPP
#define NORDLABWORKSPACE_HPP

#include <string>

namespace nordlab {

// Registry of known workspaces: %APPDATA%\NordLabAI\workspaces.jsonl
// One JSON object per line: {"id","name","path"}
std::string	Workspaces ();

// Creates the folder if needed, registers it, returns {"id","name","path"}.
std::string	CreateWorkspace (const std::string& name, const std::string& path);

// Dialogs of one workspace: [{"id","title","updatedAt","messages"}]
std::string	Dialogs (const std::string& workspaceId);

// Creates an empty dialog, returns {"id","title"}.
std::string	NewDialog (const std::string& workspaceId, const std::string& title);

// Full dialog: {"id","title","messages":[{role,content,tool_calls,ts}]}
std::string	LoadDialog (const std::string& workspaceId, const std::string& dialogId);

// Appends one message object (JSON) to the dialog file. Returns "ok" or an error.
std::string	AppendMessage (const std::string& workspaceId, const std::string& dialogId,
							   const std::string& messageJson);

// Removes the dialog file. Returns "ok" or an error.
std::string	DeleteDialog (const std::string& workspaceId, const std::string& dialogId);

// Renames a dialog (rewrites its meta line). Returns "ok" or an error.
std::string	RenameDialog (const std::string& workspaceId, const std::string& dialogId,
						   const std::string& title);

} // namespace nordlab

#endif // NORDLABWORKSPACE_HPP

