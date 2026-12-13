// *****************************************************************************
// NordLabAI - asynchronous requests
//
// Archicad runs our bridge calls on its own (UI) thread, so a blocking
// WinHTTP call freezes the whole application. Long requests therefore run on
// a worker thread and publish their result into a queue; the page polls that
// queue with NordLab.pollEvents() and resolves its own promises.
// *****************************************************************************

#ifndef NORDLABASYNC_HPP
#define NORDLABASYNC_HPP

#include <string>

namespace nordlab {

// Starts a chat completion request. Returns immediately ("started").
// provider names the connection (its URL and key); empty = the default one.
void	StartChat (const std::string& requestId, const std::string& body,
				   const std::string& provider = std::string ());

// Starts a Tapir command envelope. Returns immediately ("started").
void	StartTapir (const std::string& requestId, const std::string& envelope);

// The Commands palette talks to the same in-process Tapir server. It must not block
// Archicad's UI thread either, and it has its own result slot so that the chat page
// keeps owning the shared event queue. Start returns immediately; Poll returns the
// finished JSON once and an empty string while the request is still running.
void		StartTapirCall (const std::string& requestId, const std::string& envelope);
std::string	PollTapirCall (const std::string& requestId);

// "Check" button in Settings: a tiny chat completion used to validate the model
// and the key. Also runs on a worker thread, with the same result-slot pattern.
void		StartProviderTest (const std::string& requestId, const std::string& body);
std::string	PollProviderTest (const std::string& requestId);

// Model list of one connection (GET <url>/models), for the chat's model picker and the
// "Check" button in Settings. The last good answer is cached in the service folder
// (models\<provider>.json) and returned with "stale": true when the service cannot be
// reached. Without refresh a cache younger than a day is used as is. Polled with
// PollProviderTest; the result is
// {"ok":..,"provider":..,"status":..,"error":..,"stale":..,"fetchedAt":<unix>,"body":"<raw JSON>"}.
void		StartModelList (const std::string& requestId, const std::string& provider, bool refresh);

// Brave Search: builds the URL from an already percent-encoded query and the
// key stored in the Windows Credential Manager ("search:brave").
void	StartWebSearch (const std::string& requestId, const std::string& encodedQuery);

// Upload/OCR requests (Files API / OCR API) on a worker thread: the payload is
// the JSON object the page sends to docRead/docOcr.
void	StartDocRead (const std::string& requestId, const std::string& payloadJson);
void	StartDocOcr (const std::string& requestId, const std::string& payloadJson);

// Drains finished requests as a JSON array:
//   [{"id":"..","ok":true,"status":200,"body":".."}, {"id":"..","ok":false,"error":".."}]
std::string	PollEvents ();

} // namespace nordlab

#endif // NORDLABASYNC_HPP
