#include "http/Router.hpp"
#include "http/AutoIndex.hpp"
#include "http/FileMethodHandler.hpp"
#include "http/MimeTypes.hpp"
#include "http/PathResolver.hpp"
#include "utils/Utils.hpp"
#include <cstddef>

RouteResult::RouteResult() : action(RESPONSE), location(NULL) {}

namespace {
std::string extension(const std::string& path) {
	std::size_t slash = path.find_last_of('/');
	std::size_t dot = path.find_last_of('.');
	if (dot == std::string::npos || dot + 1 >= path.size() ||
	    (slash != std::string::npos && dot <= slash + 1) ||
	    (slash == std::string::npos && dot == 0)) {
		return "";
	}
	return path.substr(dot);
}

std::string stripLocationPrefix(const std::string& locPathRaw,
                                const std::string& path) {
	const std::string locPath = Utils::normalizePath(locPathRaw);
	if (locPath == "/") return path;
	if (path.size() >= locPath.size() &&
	    path.compare(0, locPath.size(), locPath) == 0) {
		std::string suffix = path.substr(locPath.size());
		if (suffix.empty()) return "/";
		return suffix;
	}
	return path;
}

bool matchCgiPath(const LocationConfig& loc, const std::string& fullPath,
                  const std::string& relativePath, std::string& scriptPath,
                  std::string& scriptRelative, std::string& pathInfo) {
	if (loc.getCgiExt().empty()) return false;
	std::size_t pos = 0;
	while (pos < relativePath.size()) {
		if (relativePath[pos] == '/') {
			++pos;
			continue;
		}
		std::size_t end = relativePath.find('/', pos);
		if (end == std::string::npos) end = relativePath.size();
		const std::string segment = relativePath.substr(pos, end - pos);
		if (loc.hasCgi(extension(segment))) {
			scriptRelative = relativePath.substr(0, end);
			pathInfo = relativePath.substr(end);
			if (pathInfo.size() <= fullPath.size()) {
				scriptPath =
				    fullPath.substr(0, fullPath.size() - pathInfo.size());
			} else {
				scriptPath = fullPath;
			}
			return true;
		}
		pos = end;
	}
	return false;
}

std::string allowHeader(const LocationConfig* loc) {
	if (!loc || loc->getAllowedMethods().empty()) return "GET";
	std::string out;
	const std::vector<std::string>& methods = loc->getAllowedMethods();
	for (std::size_t i = 0; i < methods.size(); ++i) {
		if (i) out += ", ";
		out += methods[i];
	}
	return out;
}

bool headerSafe(const std::string& value) {
	for (std::size_t i = 0; i < value.size(); ++i) {
		if (static_cast<unsigned char>(value[i]) < 32 || value[i] == 127)
			return false;
	}
	return true;
}

std::string joinRelative(const std::string& dir, const std::string& child) {
	if (dir.empty() || dir[dir.size() - 1] == '/') return dir + child;
	return dir + "/" + child;
}
} // namespace

HttpResponse Router::error(int status, const ServerConfig& server) {
	HttpResponse response(status);
	response.setHeader("Content-Type", "text/html; charset=utf-8");
	response.setHeader("X-Content-Type-Options", "nosniff");
	std::string page = server.getErrorPage(status);
	if (!page.empty()) {
		if (page[0] != '/') page = "/" + page;
		std::string normalized;
		std::string query;
		FileHandle file;
		struct stat info;
		if (PathResolver::normalizeTarget(page, normalized, query) == 200 &&
		    query.empty() && normalized[normalized.size() - 1] != '/' &&
		    PathResolver::openBeneath(server.getRoot(), normalized, file,
		                              info) == 200 &&
		    S_ISREG(info.st_mode) &&
		    PathResolver::readRegular(file.get(), response.body) == 200) {
			response.setHeader("Content-Type", MimeTypes::lookup(normalized));
			return response;
		}
	}
	const std::string title =
	    Utils::toString(status) + " " + HttpResponse::reason(status);
	response.body =
	    "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\">"
	    "<title>" +
	    title + "</title></head><body><h1>" + title + "</h1></body></html>\n";
	return response;
}

RouteResult Router::route(const std::string& method, const std::string& target,
                          const ServerConfig& server) {
	RouteResult result;
	if (method.empty()) {
		result.response = error(400, server);
		return result;
	}
	int status =
	    PathResolver::normalizeTarget(target, result.path, result.query);
	if (status != 200) {
		result.response = error(status, server);
		return result;
	}
	result.location = server.findLocation(result.path);
	const LocationConfig* loc = result.location;
	if ((loc && !loc->isMethodAllowed(method)) || (!loc && method != "GET")) {
		result.response = error(405, server);
		result.response.setHeader("Allow", allowHeader(loc));
		return result;
	}
	if (loc && loc->hasRedirect()) {
		if (!headerSafe(loc->getRedirectUrl())) {
			result.response = error(500, server);
			return result;
		}
		result.response.status = loc->getRedirectCode();
		result.response.setHeader("Location", loc->getRedirectUrl());
		return result;
	}
	if (loc && loc->getUploadEnable() && !loc->getUploadStore().empty()) {
		result.base = loc->getUploadStore();
		result.relativePath = stripLocationPrefix(loc->getPath(), result.path);
	} else if (loc && !loc->getAlias().empty()) {
		result.base = loc->getAlias();
		result.relativePath = stripLocationPrefix(loc->getPath(), result.path);
	} else {
		result.base = (loc && !loc->getRoot().empty()) ? loc->getRoot()
		                                               : server.getRoot();
		result.relativePath = result.path;
	}
	// Never expose, overwrite, or delete configured CGI scripts as static
	// files; route GET/HEAD/POST to CGI and reject other methods with 403.
	std::string cgiPath;
	std::string cgiRelative;
	std::string cgiPathInfo;
	if (loc && matchCgiPath(*loc, result.path, result.relativePath, cgiPath,
	                        cgiRelative, cgiPathInfo)) {
		if (method == "GET" || method == "HEAD" || method == "POST") {
			result.path = cgiPath;
			result.relativePath = cgiRelative;
			result.pathInfo = cgiPathInfo;
			result.action = RouteResult::CGI_HANDLER;
		} else {
			result.response = error(403, server);
		}
		return result;
	}
	if (method != "GET" && method != "HEAD") {
		result.action = RouteResult::METHOD_HANDLER;
		return result;
	}
	FileHandle file;
	struct stat info;
	status =
	    PathResolver::openBeneath(result.base, result.relativePath, file, info);
	if (status != 200) {
		result.response = error(status, server);
		return result;
	}
	std::string contentPath = result.path;
	if (S_ISDIR(info.st_mode)) {
		if (result.path[result.path.size() - 1] != '/') {
			result.response.status = 301;
			result.response.setHeader("Location",
			                          PathResolver::encodePath(result.path) +
			                              "/" + result.query);
			return result;
		}
		std::string index = loc ? loc->getIndex() : "";
		if (index.empty()) index = server.getIndex();
		if (index.empty()) index = "index.html";
		FileHandle indexFile;
		struct stat indexInfo;
		status =
		    PathResolver::openChild(file.get(), index, indexFile, indexInfo);
		if (status == 200 && S_ISREG(indexInfo.st_mode)) {
			contentPath += index;
			if (loc && loc->hasCgi(extension(contentPath))) {
				result.relativePath = joinRelative(result.relativePath, index);
				result.path = contentPath;
				result.action = RouteResult::CGI_HANDLER;
				return result;
			}
			status = PathResolver::readRegular(indexFile.get(),
			                                   result.response.body);
		} else if (status == 404) {
			if (!loc || !loc->getAutoindex()) {
				status = 403;
			} else {
				status = AutoIndex::generate(file.get(), result.path,
				                             result.response.body);
				if (status == 200) {
					result.response.setHeader("Content-Type",
					                          "text/html; charset=utf-8");
					result.response.setHeader("X-Content-Type-Options",
					                          "nosniff");
					return result;
				}
			}
		} else if (status == 200) {
			status = 403;
		}
	} else if (result.path[result.path.size() - 1] == '/') {
		status = 404;
	} else {
		status = PathResolver::readRegular(file.get(), result.response.body);
	}
	if (status != 200) {
		result.response = error(status, server);
		return result;
	}
	result.response.setHeader("Content-Type", MimeTypes::lookup(contentPath));
	result.response.setHeader("X-Content-Type-Options", "nosniff");
	return result;
}

RouteResult Router::route(const std::string& method, const std::string& target,
                          const std::string& contentType,
                          const std::string& body, const ServerConfig& server) {
	return FileMethodHandler::handle(method, target, contentType, body, server);
}
