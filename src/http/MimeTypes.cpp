#include "http/MimeTypes.hpp"
#include "utils/Utils.hpp"
#include <map>

namespace {
std::map<std::string, std::string> makeTypes() {
	std::map<std::string, std::string> m;
	m["html"] = m["htm"] = "text/html";
	m["css"] = "text/css";
	m["js"] = m["mjs"] = "text/javascript";
	m["txt"] = "text/plain";
	m["csv"] = "text/csv";
	m["json"] = "application/json";
	m["xml"] = "application/xml";
	m["pdf"] = "application/pdf";
	m["png"] = "image/png";
	m["jpg"] = m["jpeg"] = "image/jpeg";
	m["gif"] = "image/gif";
	m["bmp"] = "image/bmp";
	m["svg"] = "image/svg+xml";
	m["ico"] = "image/x-icon";
	m["webp"] = "image/webp";
	m["avif"] = "image/avif";
	m["woff"] = "font/woff";
	m["woff2"] = "font/woff2";
	m["ttf"] = "font/ttf";
	m["otf"] = "font/otf";
	m["mp3"] = "audio/mpeg";
	m["wav"] = "audio/wav";
	m["ogg"] = "audio/ogg";
	m["mp4"] = "video/mp4";
	m["webm"] = "video/webm";
	m["wasm"] = "application/wasm";
	m["zip"] = "application/zip";
	m["gz"] = "application/gzip";
	m["tar"] = "application/x-tar";
	return m;
}
}

std::string MimeTypes::lookup(const std::string& path) {
	static const std::map<std::string, std::string> types = makeTypes();
	const std::string ext = Utils::fileExtension(path);
	if (ext.empty()) return "application/octet-stream";
	std::map<std::string, std::string>::const_iterator it =
	    types.find(Utils::toLower(ext.substr(1)));
	return it == types.end() ? "application/octet-stream" : it->second;
}
