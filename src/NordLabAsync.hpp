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
void	StartChat (const std::string& requestId, const std::string& body);

// Starts a Tapir command envelope. Returns immediately ("started").
void	StartTapir (const std::string& requestId, const std::string& envelope);

// Brave Search: builds the URL from an already percent-encoded query and the
// token stored in settings ("braveKey").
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
