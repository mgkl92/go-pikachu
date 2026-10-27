// Tiny static file serving for the web client (no dependency on a web server).
#ifndef PKQ_WEB_STATIC_HPP_
#define PKQ_WEB_STATIC_HPP_

#include <optional>
#include <string>
#include <string_view>

namespace pkq {

// Content-Type for a file name; falls back to application/octet-stream.
std::string GuessMimeType(std::string_view path);

// Maps a URL path such as "/" or "/assets/ger/5020_face.png" onto a real file
// below `root`. Returns std::nullopt for traversal attempts and empty paths.
// "/" and directory-style URLs resolve to index.html.
std::optional<std::string> ResolveStaticPath(const std::string& root, std::string_view url_path);

// Reads the HTTP request target's path component (query string dropped).
std::string UrlPathOf(std::string_view request_target);

}  // namespace pkq

#endif  // PKQ_WEB_STATIC_HPP_
