// *****************************************************************************
// NordLabAI - which Archicad answers on which JSON API port
// *****************************************************************************

// winsock2.h must come before anything that pulls in windows.h.
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX		// windows.h min/max break std::numeric_limits<>::max() in RapidJSON (DevKit 29/30)
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#pragma comment (lib, "iphlpapi.lib")
#endif

#include "NordLabPorts.hpp"
#include "NordLabHttp.hpp"
#include "NordLabSettings.hpp"

#include <document.h>		// RapidJSON, shipped with the DevKit

#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#include <thread>


namespace nordlab {

namespace {

std::atomic<int>					ownPort { 0 };
std::mutex							resultMutex;
std::map<std::string, std::string>	results;

unsigned long	CurrentPid ()
{
#ifdef _WIN32
	return ::GetCurrentProcessId ();
#else
	return 0;
#endif
}

std::string	Envelope (const std::string& command, const std::string& parameters)
{
	std::string body = "{\"command\":\"" + command + "\"";
	if (!parameters.empty ())
		body += ",\"parameters\":" + parameters;
	return body + "}";
}

// The "result" object of a JSON API answer (or of an add-on command's response).
const rapidjson::Value*	ResultOf (const rapidjson::Document& doc)
{
	if (!doc.IsObject ())
		return nullptr;
	rapidjson::Value::ConstMemberIterator ok = doc.FindMember ("succeeded");
	if (ok != doc.MemberEnd () && ok->value.IsBool () && !ok->value.GetBool ())
		return nullptr;
	rapidjson::Value::ConstMemberIterator res = doc.FindMember ("result");
	if (res == doc.MemberEnd () || !res->value.IsObject ())
		return nullptr;
	rapidjson::Value::ConstMemberIterator inner = res->value.FindMember ("addOnCommandResponse");
	if (inner != res->value.MemberEnd ()) {
		if (!inner->value.IsObject ())
			return nullptr;
		rapidjson::Value::ConstMemberIterator failed = inner->value.FindMember ("succeeded");
		if (failed != inner->value.MemberEnd () && failed->value.IsBool () && !failed->value.GetBool ())
			return nullptr;
		return &inner->value;
	}
	return &res->value;
}

std::string	StringField (const rapidjson::Value& obj, const char* name)
{
	rapidjson::Value::ConstMemberIterator it = obj.FindMember (name);
	return (it != obj.MemberEnd () && it->value.IsString ()) ? std::string (it->value.GetString (), it->value.GetStringLength ()) : std::string ();
}

std::string	DescribeInstance (const ApiListener& l)
{
	const std::string url = "http://127.0.0.1:" + std::to_string (l.port) + "/";
	std::string out = "{\"port\":" + std::to_string (l.port) + ",\"own\":" + (l.pid == CurrentPid () ? "true" : "false");

	HttpResult alive = PostJson (url, "", Envelope ("API.IsAlive", ""), 3000);
	if (!alive.ok) {
		// Something else listens there, or this Archicad is busy.
		return out + ",\"alive\":false}";
	}
	out += ",\"alive\":true";

	HttpResult product = PostJson (url, "", Envelope ("API.GetProductInfo", ""), 5000);
	if (product.ok) {
		rapidjson::Document doc;
		doc.Parse (product.body.c_str ());
		const rapidjson::Value* r = doc.HasParseError () ? nullptr : ResultOf (doc);
		if (r != nullptr) {
			rapidjson::Value::ConstMemberIterator v = r->FindMember ("version");
			if (v != r->MemberEnd () && v->value.IsInt ())
				out += ",\"version\":" + std::to_string (v->value.GetInt ());
		}
	}

	HttpResult project = PostJson (url, "", Envelope ("API.ExecuteAddOnCommand",
		"{\"addOnCommandId\":{\"commandNamespace\":\"NordLabCommand\",\"commandName\":\"GetProjectInfo\"},\"addOnCommandParameters\":{}}"),
		10000);
	bool nordlab = false;
	if (project.ok) {
		rapidjson::Document doc;
		doc.Parse (project.body.c_str ());
		// The add-on is there when Archicad passed the command on to it, even if the
		// command itself refused (no license in that Archicad, for example).
		if (!doc.HasParseError () && doc.IsObject ()) {
			rapidjson::Value::ConstMemberIterator res = doc.FindMember ("result");
			nordlab = res != doc.MemberEnd () && res->value.IsObject () &&
					  res->value.HasMember ("addOnCommandResponse");
		}
		const rapidjson::Value* r = (nordlab ? ResultOf (doc) : nullptr);
		if (r != nullptr) {
			out += ",\"project\":\"" + JsonEscape (StringField (*r, "projectName")) + "\"";
			out += ",\"location\":\"" + JsonEscape (StringField (*r, "projectLocation")) + "\"";
			rapidjson::Value::ConstMemberIterator u = r->FindMember ("isUntitled");
			if (u != r->MemberEnd () && u->value.IsBool ())
				out += std::string (",\"untitled\":") + (u->value.GetBool () ? "true" : "false");
		}
	}
	return out + ",\"nordlab\":" + (nordlab ? "true" : "false") + "}";
}

} // namespace

std::vector<ApiListener>	ListApiListeners ()
{
	std::vector<ApiListener> out;
#ifdef _WIN32
	ULONG size = 0;
	if (::GetExtendedTcpTable (nullptr, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0) != ERROR_INSUFFICIENT_BUFFER)
		return out;
	std::vector<unsigned char> buffer (size + 1024);
	size = static_cast<ULONG> (buffer.size ());
	if (::GetExtendedTcpTable (buffer.data (), &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_LISTENER, 0) != NO_ERROR)
		return out;
	const MIB_TCPTABLE_OWNER_PID* table = reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*> (buffer.data ());
	for (DWORD i = 0; i < table->dwNumEntries; ++i) {
		const MIB_TCPROW_OWNER_PID& row = table->table[i];
		// dwLocalPort holds the port in network byte order in its low 16 bits.
		const int port = static_cast<int> (((row.dwLocalPort & 0xFF) << 8) | ((row.dwLocalPort >> 8) & 0xFF));
		if (port < kFirstApiPort || port > kLastApiPort)
			continue;
		if (std::none_of (out.begin (), out.end (), [port] (const ApiListener& l) { return l.port == port; }))
			out.push_back ({ port, row.dwOwningPid });
	}
	std::sort (out.begin (), out.end (), [] (const ApiListener& a, const ApiListener& b) { return a.port < b.port; });
#endif
	return out;
}

int		OwnApiPort ()
{
	const int known = ownPort.load ();
	if (known != 0)
		return known;
	const unsigned long pid = CurrentPid ();
	for (const ApiListener& l : ListApiListeners ()) {
		if (pid != 0 && l.pid == pid) {
			ownPort.store (l.port);
			return l.port;
		}
	}
	// Not listening yet (or the table could not be read): the old default, not cached.
	return kFirstApiPort;
}

std::string	OwnApiUrl ()
{
	return "http://127.0.0.1:" + std::to_string (OwnApiPort ()) + "/";
}

void	StartArchicadInstances (const std::string& requestId)
{
	std::thread ([requestId] () {
		std::vector<std::thread>	workers;
		std::vector<ApiListener>	listeners = ListApiListeners ();
		std::vector<std::string>	parts (listeners.size ());
		for (std::size_t i = 0; i < listeners.size (); ++i)
			workers.emplace_back ([&parts, &listeners, i] () { parts[i] = DescribeInstance (listeners[i]); });
		for (std::thread& w : workers)
			w.join ();
		std::string json = "{\"ok\":true,\"instances\":[";
		for (std::size_t i = 0; i < parts.size (); ++i)
			json += (i ? "," : "") + parts[i];
		json += "]}";
		std::lock_guard<std::mutex> lock (resultMutex);
		results[requestId] = json;
	}).detach ();
}

std::string	PollArchicadInstances (const std::string& requestId)
{
	std::lock_guard<std::mutex> lock (resultMutex);
	std::map<std::string, std::string>::iterator it = results.find (requestId);
	if (it == results.end ())
		return std::string ();
	const std::string json = it->second;
	results.erase (it);
	return json;
}

} // namespace nordlab
