#include "pkq/web_static.hpp"

#include <filesystem>
#include <vector>

namespace pkq {
namespace {

std::string ExtensionOf(std::string_view path) {
  const size_t dot = path.find_last_of('.');
  const size_t slash = path.find_last_of('/');
  if (dot == std::string_view::npos) return {};
  if (slash != std::string_view::npos && dot < slash) return {};
  std::string extension(path.substr(dot));
  for (char& c : extension) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return extension;
}

}  // namespace

std::string GuessMimeType(std::string_view path) {
  const std::string extension = ExtensionOf(path);
  if (extension == ".html" || extension == ".htm") return "text/html; charset=utf-8";
  if (extension == ".js" || extension == ".mjs") return "text/javascript; charset=utf-8";
  if (extension == ".css") return "text/css; charset=utf-8";
  if (extension == ".json") return "application/json; charset=utf-8";
  if (extension == ".map") return "application/json; charset=utf-8";
  if (extension == ".svg") return "image/svg+xml";
  if (extension == ".png") return "image/png";
  if (extension == ".jpg" || extension == ".jpeg") return "image/jpeg";
  if (extension == ".webp") return "image/webp";
  if (extension == ".ico") return "image/x-icon";
  if (extension == ".woff2") return "font/woff2";
  if (extension == ".woff") return "font/woff";
  if (extension == ".ttf") return "font/ttf";
  if (extension == ".wasm") return "application/wasm";
  if (extension == ".txt") return "text/plain; charset=utf-8";
  return "application/octet-stream";
}

std::string UrlPathOf(std::string_view request_target) {
  const size_t question = request_target.find('?');
  std::string_view path = question == std::string_view::npos
                              ? request_target
                              : request_target.substr(0, question);
  // Absolute-form targets ("http://host/path") are legal in HTTP/1.1.
  const size_t scheme = path.find("://");
  if (scheme != std::string_view::npos) {
    const size_t slash = path.find('/', scheme + 3);
    path = slash == std::string_view::npos ? std::string_view("/") : path.substr(slash);
  }
  if (path.empty() || path.front() != '/') return {};
  std::string out(path);
  // Percent-decode the small set that shows up in asset names.
  std::string decoded;
  decoded.reserve(out.size());
  for (size_t i = 0; i < out.size(); ++i) {
    if (out[i] == '%' && i + 2 < out.size()) {
      const auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
      };
      const int high = hex(out[i + 1]);
      const int low = hex(out[i + 2]);
      if (high >= 0 && low >= 0) {
        decoded.push_back(static_cast<char>(high * 16 + low));
        i += 2;
        continue;
      }
    }
    decoded.push_back(out[i]);
  }
  return decoded;
}

std::optional<std::string> ResolveStaticPath(const std::string& root, std::string_view url_path) {
  const std::string path = UrlPathOf(url_path);
  if (path.empty()) return std::nullopt;

  std::vector<std::string> segments;
  size_t start = 0;
  while (start <= path.size()) {
    const size_t slash = path.find('/', start);
    const std::string_view segment = slash == std::string::npos
                                         ? std::string_view(path).substr(start)
                                         : std::string_view(path).substr(start, slash - start);
    if (segment == "..") return std::nullopt;  // no traversal
    if (!segment.empty() && segment != ".") segments.emplace_back(segment);
    if (slash == std::string::npos) break;
    start = slash + 1;
  }
  if (segments.empty()) segments.emplace_back("index.html");
  if (!path.empty() && path.back() == '/') segments.emplace_back("index.html");

  std::filesystem::path resolved(root);
  for (const std::string& segment : segments) resolved /= segment;

  std::error_code error;
  if (!std::filesystem::is_regular_file(resolved, error)) return std::nullopt;
  return resolved.string();
}

}  // namespace pkq
