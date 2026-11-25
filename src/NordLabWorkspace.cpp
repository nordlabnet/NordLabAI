// *****************************************************************************
// NordLabAI - workspaces and dialog history (implementation)
// *****************************************************************************

#include "NordLabWorkspace.hpp"
#include "NordLabSettings.hpp"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

namespace fs = std::filesystem;

namespace nordlab {

namespace {

std::string	NowStamp ()
{
	using namespace std::chrono;
	const auto ms = duration_cast<milliseconds> (system_clock::now ().time_since_epoch ()).count ();
	return std::to_string ((long long) ms);
}

std::string	NewId (const std::string& prefix)
{
	static unsigned counter = 0;
	++counter;
	return prefix + "-" + NowStamp () + "-" + std::to_string (counter);
}

fs::path	RegistryPath ()
{
	return fs::path (DataDir ()) / "workspaces.jsonl";
}

std::vector<std::string>	ReadLines (const fs::path& path)
{
	std::vector<std::string>	lines;
	std::ifstream				in (path, std::ios::binary);
	if (!in)
		return lines;

	std::string line;
	while (std::getline (in, line)) {
		if (!line.empty () && line.back () == '\r')
			line.pop_back ();
		if (!line.empty ())
			lines.push_back (line);
	}
	return lines;
}

bool	WriteFile (const fs::path& path, const std::string& content, bool append)
{
	std::error_code ec;
	fs::create_directories (path.parent_path (), ec);

	std::ofstream out (path, std::ios::binary | (append ? std::ios::app : std::ios::trunc));
	if (!out)
		return false;
	out.write (content.data (), (std::streamsize) content.size ());
	return out.good ();
}

// Registry lookup: returns the workspace path for the id, or an empty path.
fs::path	WorkspacePath (const std::string& workspaceId)
{
	for (const std::string& line : ReadLines (RegistryPath ())) {
		if (GetJsonString (line, "id", "") == workspaceId)
			return fs::path (GetJsonString (line, "path", ""));
	}
	return fs::path ();
}

fs::path	DialogsDir (const std::string& workspaceId)
{
	const fs::path ws = WorkspacePath (workspaceId);
	if (ws.empty ())
		return fs::path ();
	return ws / ".nordlab" / "dialogs";
}

bool	IsSafeId (const std::string& id)
{
	if (id.empty () || id.size () > 64)
		return false;
	for (const char c : id) {
		const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
						(c >= '0' && c <= '9') || c == '-' || c == '_';
		if (!ok)
			return false;
	}
	return true;
}

} // namespace

std::string	Workspaces ()
{
	std::string out = "[";
	bool		first = true;

	for (const std::string& line : ReadLines (RegistryPath ())) {
		const std::string id = GetJsonString (line, "id", "");
		if (id.empty ())
			continue;
		std::error_code ec;
		const bool exists = fs::exists (fs::path (GetJsonString (line, "path", "")), ec);

		if (!first)
			out += ",";
		first = false;
		out += "{\"id\":\"" + JsonEscape (id) + "\"";
		out += ",\"name\":\"" + JsonEscape (GetJsonString (line, "name", "")) + "\"";
		out += ",\"path\":\"" + JsonEscape (GetJsonString (line, "path", "")) + "\"";
		out += ",\"exists\":";
		out += exists ? "true" : "false";
		out += "}";
	}
	out += "]";
	return out;
}

std::string	CreateWorkspace (const std::string& name, const std::string& path)
{
	const std::string	title = name.empty () ? std::string ("Workspace") : name;
	fs::path			dir (path);

	if (dir.empty ()) {
		const char* home = std::getenv ("USERPROFILE");
		// Workspaces are user-owned folders, not part of the AI root:
		// keep them outside Documents\NordLabAI.
		dir = fs::path (home != nullptr ? home : ".") / "Documents" / "NordLabAI Workspaces" / title;
	}

	std::error_code ec;
	fs::create_directories (dir, ec);
	if (!fs::exists (dir, ec))
		return std::string ();

	// The only place the add-on creates inside a workspace.
	fs::create_directories (dir / ".nordlab" / "dialogs", ec);

	const std::string id = NewId ("ws");
	const std::string record = "{\"id\":\"" + id + "\",\"name\":\"" + JsonEscape (title) +
							   "\",\"path\":\"" + JsonEscape (dir.string ()) + "\"}";

	if (!WriteFile (RegistryPath (), record + "\n", true))
		return std::string ();

	return "{\"id\":\"" + id + "\",\"name\":\"" + JsonEscape (title) +
		   "\",\"path\":\"" + JsonEscape (dir.string ()) + "\"}";
}

std::string	Dialogs (const std::string& workspaceId)
{
	const fs::path dir = DialogsDir (workspaceId);
	if (dir.empty ())
		return "[]";

	std::error_code	ec;
	std::string		out = "[";
	bool			first = true;

	if (fs::exists (dir, ec)) {
		std::vector<fs::path> files;
		for (const auto& entry : fs::directory_iterator (dir, ec))
			if (entry.path ().extension () == ".jsonl")
				files.push_back (entry.path ());

		// newest first
		for (size_t i = 0; i < files.size (); ++i)
			for (size_t j = i + 1; j < files.size (); ++j)
				if (fs::last_write_time (files[j], ec) > fs::last_write_time (files[i], ec))
					std::swap (files[i], files[j]);

		for (const fs::path& file : files) {
			const std::vector<std::string> lines = ReadLines (file);
			std::string title = file.stem ().string ();
			size_t count = 0;
			for (const std::string& line : lines) {
				if (line.find ("\"type\":\"meta\"") != std::string::npos)
					title = GetJsonString (line, "title", title);
				else if (line.find ("\"type\":\"msg\"") != std::string::npos)
					++count;
			}
			if (!first)
				out += ",";
			first = false;
			out += "{\"id\":\"" + JsonEscape (file.stem ().string ()) + "\"";
			out += ",\"title\":\"" + JsonEscape (title) + "\"";
			out += ",\"messages\":" + std::to_string (count) + "}";
		}
	}
	out += "]";
	return out;
}

std::string	NewDialog (const std::string& workspaceId, const std::string& title)
{
	const fs::path dir = DialogsDir (workspaceId);
	if (dir.empty ())
		return std::string ();

	const std::string id = NewId ("dlg");
	const std::string meta = "{\"type\":\"meta\",\"title\":\"" +
							 JsonEscape (title.empty () ? std::string ("Dialog") : title) +
							 "\",\"createdAt\":\"" + NowStamp () + "\"}";

	if (!WriteFile (dir / (id + ".jsonl"), meta + "\n", false))
		return std::string ();

	return "{\"id\":\"" + id + "\",\"title\":\"" + JsonEscape (title) + "\"}";
}

std::string	LoadDialog (const std::string& workspaceId, const std::string& dialogId)
{
	if (!IsSafeId (dialogId))
		return std::string ();

	const fs::path dir = DialogsDir (workspaceId);
	if (dir.empty ())
		return std::string ();

	const std::vector<std::string> lines = ReadLines (dir / (dialogId + ".jsonl"));
	std::string title = dialogId;
	std::string messages = "[";
	bool		first = true;

	for (const std::string& line : lines) {
		if (line.find ("\"type\":\"meta\"") != std::string::npos) {
			title = GetJsonString (line, "title", title);
			continue;
		}
		if (line.find ("\"type\":\"msg\"") == std::string::npos)
			continue;
		if (!first)
			messages += ",";
		first = false;
		messages += line;
	}
	messages += "]";

	return "{\"id\":\"" + JsonEscape (dialogId) + "\",\"title\":\"" + JsonEscape (title) +
		   "\",\"messages\":" + messages + "}";
}

std::string	AppendMessage (const std::string& workspaceId, const std::string& dialogId,
						   const std::string& messageJson)
{
	if (!IsSafeId (dialogId))
		return "bad dialog id";

	const fs::path dir = DialogsDir (workspaceId);
	if (dir.empty ())
		return "unknown workspace";

	const fs::path file = dir / (dialogId + ".jsonl");
	if (!fs::exists (file))
		return "unknown dialog";

	if (!WriteFile (file, messageJson + "\n", true))
		return "write failed";
	return "ok";
}

std::string	DeleteDialog (const std::string& workspaceId, const std::string& dialogId)
{
	if (!IsSafeId (dialogId))
		return "bad dialog id";

	const fs::path dir = DialogsDir (workspaceId);
	if (dir.empty ())
		return "unknown workspace";

	std::error_code ec;
	fs::remove (dir / (dialogId + ".jsonl"), ec);
	return ec ? "delete failed" : "ok";
}

std::string	RenameDialog (const std::string& workspaceId, const std::string& dialogId,
						   const std::string& title)
{
	if (!IsSafeId (dialogId) || title.empty ())
		return "bad arguments";

	const fs::path dir = DialogsDir (workspaceId);
	if (dir.empty ())
		return "unknown workspace";

	const fs::path				file = dir / (dialogId + ".jsonl");
	const std::vector<std::string>	lines = ReadLines (file);
	if (lines.empty ())
		return "unknown dialog";

	// Rewrite the meta line, keep every message untouched.
	const std::string meta = "{\"type\":\"meta\",\"title\":\"" + JsonEscape (title) +
							 "\",\"updatedAt\":\"" + NowStamp () + "\"}";

	std::string body = meta + "\n";
	for (size_t i = 0; i < lines.size (); ++i) {
		if (lines[i].find ("\"type\":\"meta\"") != std::string::npos)
			continue;
		body += lines[i] + "\n";
	}

	if (!WriteFile (file, body, false))
		return "write failed";
	return "ok";
}

} // namespace nordlab

