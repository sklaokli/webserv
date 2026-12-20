#include "http/HttpResponse.hpp"
#include <cctype>
#include <sstream>
#include <stdexcept>

namespace {
bool isContentLengthHeader(const std::string& name) {
	static const std::string target = "content-length";
	if (name.size() != target.size()) return false;
	for (size_t i = 0; i < name.size(); ++i) {
		if (std::tolower(static_cast<unsigned char>(name[i])) != target[i])
			return false;
	}
	return true;
}

bool validHeaderName(const std::string& name) {
	if (name.empty()) return false;
	for (size_t i = 0; i < name.size(); ++i) {
		unsigned char c = static_cast<unsigned char>(name[i]);
		if (c <= 32 || c >= 127 || c == ':') return false;
	}
	return true;
}

bool validHeaderValue(const std::string& value) {
	for (size_t i = 0; i < value.size(); ++i) {
		unsigned char c = static_cast<unsigned char>(value[i]);
		if ((c < 32 && c != '\t') || c == 127) return false;
	}
	return true;
}
}

HttpResponse::HttpResponse(int code) : status(code) {}

std::string HttpResponse::reason(int code) {
	switch (code) {
		case 200:
			return "OK";
		case 201:
			return "Created";
		case 202:
			return "Accepted";
		case 204:
			return "No Content";
		case 300:
			return "Multiple Choices";
		case 301:
			return "Moved Permanently";
		case 302:
			return "Found";
		case 303:
			return "See Other";
		case 304:
			return "Not Modified";
		case 307:
			return "Temporary Redirect";
		case 308:
			return "Permanent Redirect";
		case 400:
			return "Bad Request";
		case 403:
			return "Forbidden";
		case 404:
			return "Not Found";
		case 405:
			return "Method Not Allowed";
		case 408:
			return "Request Timeout";
		case 409:
			return "Conflict";
		case 411:
			return "Length Required";
		case 413:
			return "Payload Too Large";
		case 414:
			return "URI Too Long";
		case 415:
			return "Unsupported Media Type";
		case 500:
			return "Internal Server Error";
		case 501:
			return "Not Implemented";
		case 502:
			return "Bad Gateway";
		case 503:
			return "Service Unavailable";
		case 504:
			return "Gateway Timeout";
		case 505:
			return "HTTP Version Not Supported";
		default:
			return "Response";
	}
}

std::string HttpResponse::serialize(bool head) const {
	std::ostringstream out;
	out << "HTTP/1.1 " << status << " " << reason(status) << "\r\n";
	for (std::map<std::string, std::string>::const_iterator it =
	         headers.begin();
	     it != headers.end(); ++it) {
		if (!validHeaderName(it->first) || !validHeaderValue(it->second))
			throw std::runtime_error("Invalid response header");
		if (!isContentLengthHeader(it->first))
			out << it->first << ": " << it->second << "\r\n";
	}
	const bool noBody =
	    (status >= 100 && status < 200) || status == 204 || status == 304;
	if (!noBody) out << "Content-Length: " << body.size() << "\r\n";
	out << "\r\n";
	if (!head && !noBody) out << body;
	return out.str();
}
