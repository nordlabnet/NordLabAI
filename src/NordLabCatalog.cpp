// *****************************************************************************
// NordLabAI - Tapir command catalog reader
// *****************************************************************************

#include "APIEnvir.h"		// windows.h via Win32Interface.hpp
#include "NordLabCatalog.hpp"
#include "NordLabSettings.hpp"
#include "NordLabHttp.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace nordlab {

static std::string	ReadFile (const fs::path& path)
{
	std::ifstream in (path, std::ios::binary);
	if (!in)
		return std::string ();
	std::ostringstream ss;
	ss << in.rdbuf ();
	return ss.str ();
}

std::string	ModuleDir ()
{
	HMODULE	module = nullptr;
	bool	ok = ::GetModuleHandleExW (
		GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		reinterpret_cast<LPCWSTR> (&ModuleDir), &module) != FALSE;

	if (ok && module != nullptr) {
		wchar_t	buffer[MAX_PATH * 2] = { 0 };
		const DWORD len = ::GetModuleFileNameW (module, buffer, (DWORD) (sizeof (buffer) / sizeof (buffer[0])));
		if (len > 0) {
			fs::path p (std::wstring (buffer, len));
			return p.parent_path ().string ();
		}
	}

	return DataDir ();
}

static fs::path	CatalogRoot ()
{
	const fs::path nearExe = fs::path (ModuleDir ()) / "catalog";
	std::error_code ec;
	if (fs::exists (nearExe / "index.json", ec))
		return nearExe;

	const fs::path inData = fs::path (DataDir ()) / "catalog";
	if (fs::exists (inData / "index.json", ec))
		return inData;

	return nearExe;		// report the expected location in diagnostics
}

std::string	CatalogIndex ()
{
	return ReadFile (CatalogRoot () / "index.json");
}

std::string	CatalogMeta ()
{
	return ReadFile (CatalogRoot () / "meta.json");
}

std::string	CatalogGlossary ()
{
	return ReadFile (CatalogRoot () / "glossary.json");
}

std::string	CatalogLabels ()
{
	return ReadFile (CatalogRoot () / "labels.json");
}

std::string	CatalogRecipes ()
{
	return ReadFile (CatalogRoot () / "recipes.json");
}

std::string	CatalogUnsafeCommands ()
{
	return ReadFile (CatalogRoot () / "unsafe_commands.json");
}

static bool	IsSafeName (const std::string& name)
{
	if (name.empty () || name.size () > 80)
		return false;
	for (const char c : name) {
		const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
						(c >= '0' && c <= '9') || c == '_';
		if (!ok)
			return false;
	}
	return true;
}

std::string	CatalogCommand (const std::string& name)
{
	if (!IsSafeName (name))
		return std::string ();

	return ReadFile (CatalogRoot () / "commands" / (name + ".json"));
}

std::string	CatalogStatus ()
{
	const fs::path	root = CatalogRoot ();
	std::error_code	ec;

	std::string out = "{\"moduleDir\":\"" + JsonEscape (ModuleDir ());
	out += "\",\"catalogDir\":\"" + JsonEscape (root.string ());
	out += "\",\"hasIndex\":" + std::string (fs::exists (root / "index.json", ec) ? "true" : "false");
	out += ",\"hasLabels\":" + std::string (fs::exists (root / "labels.json", ec) ? "true" : "false");
	out += ",\"hasRecipes\":" + std::string (fs::exists (root / "recipes.json", ec) ? "true" : "false");
	out += ",\"hasUnsafe\":" + std::string (fs::exists (root / "unsafe_commands.json", ec) ? "true" : "false");

	size_t files = 0;
	if (fs::exists (root / "commands", ec)) {
		for (const auto& e : fs::directory_iterator (root / "commands", ec))
			if (e.path ().extension () == ".json")
				++files;
	}
	out += ",\"commandFiles\":" + std::to_string (files);
	out += "}";
	return out;
}

} // namespace nordlab
