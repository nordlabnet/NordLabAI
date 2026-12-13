// *****************************************************************************
// NordLabAI - workspaces and dialog history (implementation)
// *****************************************************************************

#include "NordLabWorkspace.hpp"
#include "NordLabSettings.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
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

// Local time stamps of the journal: "YYYY-MM-DD" and "YYYY-MM-DDTHH:MM:SS".
// They compare lexicographically, which is what the age filters rely on.
std::string	TimeStamp (int offsetDays, bool withTime)
{
	std::time_t		now = std::time (nullptr) + (std::time_t) offsetDays * 24 * 60 * 60;
	std::tm			tmLocal = {};
#if defined (_WIN32)
	localtime_s (&tmLocal, &now);
#else
	localtime_r (&now, &tmLocal);
#endif
	char buffer[32] = { 0 };
	std::strftime (buffer, sizeof (buffer), withTime ? "%Y-%m-%dT%H:%M:%S" : "%Y-%m-%d", &tmLocal);
	return std::string (buffer);
}

fs::path	JournalPath (const std::string& workspaceId)
{
	const fs::path ws = WorkspacePath (workspaceId);
	if (ws.empty ())
		return fs::path ();
	return ws / ".nordlab" / "journal.jsonl";
}

} // namespace

std::string	Workspaces ()
{
	// The registry is append-only: the last record of an id is the current one.
	std::vector<std::string>	unique;
	for (const std::string& record : ReadLines (RegistryPath ())) {
		const std::string id = GetJsonString (record, "id", "");
		if (id.empty ())
			continue;
		bool replaced = false;
		for (std::string& known : unique) {
			if (GetJsonString (known, "id", "") == id) {
				known = record;
				replaced = true;
				break;
			}
		}
		if (!replaced)
			unique.push_back (record);
	}

	std::string out = "[";
	bool		first = true;

	for (const std::string& line : unique) {
		const std::string id = GetJsonString (line, "id", "");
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

std::string	RenameWorkspace (const std::string& workspaceId, const std::string& name)
{
	if (!IsSafeId (workspaceId) || name.empty ())
		return std::string ();

	std::vector<std::string> records = ReadLines (RegistryPath ());
	bool					 found = false;
	for (std::string& record : records) {
		if (GetJsonString (record, "id", "") != workspaceId)
			continue;
		record = "{\"id\":\"" + JsonEscape (workspaceId) + "\",\"name\":\"" + JsonEscape (name) +
				 "\",\"path\":\"" + JsonEscape (GetJsonString (record, "path", "")) + "\"}";
		found = true;
		break;
	}
	if (!found)
		return std::string ();

	std::string all;
	for (const std::string& record : records)
		all += record + "\n";
	if (!WriteFile (RegistryPath (), all, false))
		return std::string ();
	return "{\"ok\":true}";
}

std::string	DeleteWorkspace (const std::string& workspaceId)
{
	if (!IsSafeId (workspaceId))
		return std::string ();

	const std::vector<std::string> records = ReadLines (RegistryPath ());
	std::vector<std::string>	   kept;
	bool						   found = false;
	for (const std::string& record : records) {
		if (GetJsonString (record, "id", "") == workspaceId) {
			found = true;
			continue;
		}
		kept.push_back (record);
	}
	if (!found)
		return std::string ();

	std::string all;
	for (const std::string& record : kept)
		all += record + "\n";
	if (!WriteFile (RegistryPath (), all, false))
		return std::string ();
	return "{\"ok\":true}";
}

std::string	WorkspaceInstructions (const std::string& workspaceId)
{
	if (!IsSafeId (workspaceId))
		return "{\"ok\":false,\"error\":\"bad workspace id\"}";

	const fs::path ws = WorkspacePath (workspaceId);
	if (ws.empty ())
		return "{\"ok\":false,\"error\":\"unknown workspace\"}";

	std::ifstream in (ws / ".nordlab" / "instructions.md", std::ios::binary);
	if (!in)
		return "{\"ok\":true,\"text\":\"\"}";

	std::ostringstream ss;
	ss << in.rdbuf ();
	return "{\"ok\":true,\"text\":\"" + JsonEscape (ss.str ()) + "\"}";
}

std::string	SetWorkspaceInstructions (const std::string& workspaceId, const std::string& text)
{
	if (!IsSafeId (workspaceId))
		return "{\"ok\":false,\"error\":\"bad workspace id\"}";

	const fs::path ws = WorkspacePath (workspaceId);
	if (ws.empty ())
		return "{\"ok\":false,\"error\":\"unknown workspace\"}";

	// Keep every prompt of the workspace bounded: the text is sent each turn.
	std::string body = text;
	if (body.size () > 8000)
		body.resize (8000);

	const fs::path	dir = ws / ".nordlab";
	std::error_code ec;
	fs::create_directories (dir, ec);
	if (!WriteFile (dir / "instructions.md", body, false))
		return "{\"ok\":false,\"error\":\"cannot write instructions\"}";
	return "{\"ok\":true,\"bytes\":" + std::to_string (body.size ()) + "}";
}

std::string	JournalAppend (const std::string& payloadJson)
{
	const std::string	wsId = GetJsonString (payloadJson, "ws", "");
	const std::string	line = GetJsonString (payloadJson, "line", "");
	if (!IsSafeId (wsId) || line.empty () || line.size () > 8000)
		return "{\"ok\":false,\"error\":\"bad journal entry\"}";

	const fs::path file = JournalPath (wsId);
	if (file.empty ())
		return "{\"ok\":false,\"error\":\"unknown workspace\"}";

	std::error_code ec;
	fs::create_directories (file.parent_path (), ec);

	// Keep ~5 MB: when the file passes 4 MB drop the entries older than 30 days
	// and cut the oldest lines until the rest fits.
	const unsigned long long cap = 4ull * 1024 * 1024;
	if (fs::exists (file, ec) && fs::file_size (file, ec) > cap) {
		const std::vector<std::string> lines = ReadLines (file);
		size_t						   start = lines.size ();
		unsigned long long			   bytes = 0;
		while (start > 0) {
			const unsigned long long size = lines[start - 1].size () + 1;
			if (bytes + size > cap)
				break;
			bytes += size;
			--start;
		}

		const std::string cutoff = TimeStamp (-30, false);
		std::string		  kept;
		for (size_t i = start; i < lines.size (); ++i) {
			const std::string ts = GetJsonString (lines[i], "ts", "");
			if (ts.size () >= 10 && ts.substr (0, 10) < cutoff)
				continue;
			kept += lines[i] + "\n";
		}
		WriteFile (file, kept, false);
	}

	if (!WriteFile (file, line + "\n", true))
		return "{\"ok\":false,\"error\":\"cannot write the journal\"}";
	return "{\"ok\":true}";
}

std::string	JournalFind (const std::string& payloadJson)
{
	const std::string wsId = GetJsonString (payloadJson, "ws", "");
	if (!IsSafeId (wsId))
		return "{\"ok\":false,\"error\":\"bad workspace id\"}";

	const fs::path file = JournalPath (wsId);
	if (file.empty ())
		return "{\"ok\":false,\"error\":\"unknown workspace\"}";

	const std::string	status = GetJsonString (payloadJson, "status", "");
	const std::string	command = GetJsonString (payloadJson, "command", "");
	const std::string	contains = GetJsonString (payloadJson, "contains", "");
	// The page sends numbers, not strings: GetJsonString would read the next key's
	// quote instead, and the 10-minute repeat window silently became 30 days.
	int					sinceMinutes = GetJsonInt (payloadJson, "sinceMinutes", 0);
	int					sinceDays = GetJsonInt (payloadJson, "sinceDays", 30);
	int					limit = GetJsonInt (payloadJson, "limit", 20);

	if (limit < 1)
		limit = 20;
	if (limit > 100)
		limit = 100;
	if (sinceMinutes < 0)
		sinceMinutes = 0;
	if (sinceDays <= 0)
		sinceDays = 30;

	// Entries carry "YYYY-MM-DDTHH:MM:SS"; both bounds compare lexicographically.
	std::string bound;
	if (sinceMinutes > 0) {
		std::time_t		now = std::time (nullptr) - (std::time_t) sinceMinutes * 60;
		std::tm			tmLocal = {};
#if defined (_WIN32)
		localtime_s (&tmLocal, &now);
#else
		localtime_r (&now, &tmLocal);
#endif
		char buffer[32] = { 0 };
		std::strftime (buffer, sizeof (buffer), "%Y-%m-%dT%H:%M:%S", &tmLocal);
		bound = buffer;
	} else {
		bound = TimeStamp (-sinceDays, false);
	}

	const std::vector<std::string> lines = ReadLines (file);
	std::string					   out = "{\"ok\":true,\"entries\":[";
	int							   found = 0;
	for (size_t i = lines.size (); i > 0 && found < limit; --i) {
		const std::string& line = lines[i - 1];
		const std::string  ts = GetJsonString (line, "ts", "");
		if (ts.empty () || ts < bound)
			continue;
		if (!status.empty () && GetJsonString (line, "status", "") != status)
			continue;
		if (!command.empty () && GetJsonString (line, "command", "") != command)
			continue;
		if (!contains.empty () && line.find (contains) == std::string::npos)
			continue;
		if (found > 0)
			out += ",";
		out += line;
		++found;
	}
	out += "],\"count\":" + std::to_string (found) + ",\"returned\":" + std::to_string (found) + "}";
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
	std::string model;
	std::string provider;
	std::string messages = "[";
	bool		first = true;

	for (const std::string& line : lines) {
		if (line.find ("\"type\":\"meta\"") != std::string::npos) {
			title = GetJsonString (line, "title", title);
			continue;
		}
		// The model picked in the chat for this dialog; the last record wins.
		if (line.find ("\"type\":\"model\"") != std::string::npos) {
			model = GetJsonString (line, "model", "");
			provider = GetJsonString (line, "provider", "");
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
		   "\",\"model\":\"" + JsonEscape (model) + "\",\"provider\":\"" + JsonEscape (provider) +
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

