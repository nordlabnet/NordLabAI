// *****************************************************************************
// NordLabAI - which Archicad answers on which JSON API port
//
// Every running Archicad opens its JSON API on the first free port from 19723 up
// (19723..19744). The port of THIS Archicad is found by asking Windows which
// process listens on each of those ports, so the palette always drives its own
// Archicad, also when several are open.
// *****************************************************************************

#ifndef NORDLABPORTS_HPP
#define NORDLABPORTS_HPP

#include <string>
#include <vector>

namespace nordlab {

constexpr int	kFirstApiPort = 19723;
constexpr int	kLastApiPort = 19744;

struct ApiListener {
	int				port = 0;
	unsigned long	pid = 0;
};

// Ports 19723..19744 that some process listens on, sorted, with the owner process.
std::vector<ApiListener>	ListApiListeners ();

// The JSON API port of this Archicad; 19723 when it cannot be found (yet).
int				OwnApiPort ();
std::string		OwnApiUrl ();		// "http://127.0.0.1:<OwnApiPort>/"

// Settings, "Archicad for other programs": every running Archicad with its project, on a
// worker thread (it calls each instance's JSON API, this one included). Polled with
// PollArchicadInstances, which returns once
// {"ok":true,"instances":[{"port":19723,"own":true,"version":28,"nordlab":true,
//   "project":"House","untitled":false,"location":"C:\\..\\House.pln"}, ...]}
// and an empty string while the scan still runs.
void			StartArchicadInstances (const std::string& requestId);
std::string		PollArchicadInstances (const std::string& requestId);

} // namespace nordlab

#endif // NORDLABPORTS_HPP
