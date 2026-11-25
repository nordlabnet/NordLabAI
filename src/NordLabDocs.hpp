// *****************************************************************************
// NordLabAI - AI document reading through the DeepSeek APIs
//
// PDF/Word/PowerPoint files are uploaded to the Files API and referenced in the
// chat as a document block; spreadsheets and plain text use the user_data
// purpose; the OCR API returns page text for table extraction.
//
// Every entry point first checks the "cloudDocs" setting and the provider.
// *****************************************************************************

#ifndef NORDLABDOCS_HPP
#define NORDLABDOCS_HPP

#include <string>

namespace nordlab {

// Upload a document to the Files API (or reuse the cached file_id).
// Payload: {"path":"data/in/x.pdf","purpose":"auto|text|layout|user_data"}
std::string	ReadDocument (const std::string& payloadJson);

// Empty when the file can be sent as a document, otherwise the reason to show
// to the user (unsupported format, too large, unreadable). Absolute UTF-8 path.
std::string	CheckDocument (const std::string& absoluteUtf8Path);

// OCR page text with coordinates for table extraction.
// Payload: {"path":"data/in/x.pdf","firstPage":1,"lastPage":5}
std::string	OcrDocument (const std::string& payloadJson);

// Files API metadata / deletion by file_id.
std::string	DocInfo (const std::string& payloadJson);
std::string	DocCleanup (const std::string& payloadJson);

// Settings and cache summary for the Settings palette.
std::string	DocsStatus ();

} // namespace nordlab

#endif // NORDLABDOCS_HPP
