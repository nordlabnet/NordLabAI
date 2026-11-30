#include "NordLabDiag.hpp"

#include "APIEnvir.h"
#include "ACAPinc.h"

#include <filesystem>
#include <fstream>
#include <mutex>

#ifdef _WIN32
#include <windows.h>
#endif

namespace nordlab {

namespace {

std::mutex	g_logMutex;

std::string	LogPath ()
{
#ifdef _WIN32
	char buffer[MAX_PATH] = { 0 };
	const DWORD length = ::GetTempPathA (MAX_PATH, buffer);
	if (length > 0 && length < MAX_PATH) {
		std::string path (buffer, length);
		path += "nordlab-startup.log";
		return path;
	}
#endif
	return "nordlab-startup.log";
}

} // namespace

void	Log (const std::string& line)
{
	std::lock_guard<std::mutex> lock (g_logMutex);
	const std::string path = LogPath ();

	// Keep the file small across many starts: drop old lines past 64 KB.
	std::error_code ec;
	if (std::filesystem::exists (path, ec) && std::filesystem::file_size (path, ec) > 64 * 1024 && !ec) {
		std::filesystem::resize_file (path, 0, ec);
	}

	std::ofstream out (path.c_str (), std::ios::app);
	if (!out.is_open ())
		return;
	out << line << "\n";
	out.flush ();
}

} // namespace nordlab
