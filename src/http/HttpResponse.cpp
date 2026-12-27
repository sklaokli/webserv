#include "http/HttpResponse.hpp"
#include "utils/Utils.hpp"
#include <cctype>
#include <cstddef>
#include <stdexcept>

namespace {
bool headerNameEquals(const std::string& a, const std::string& b) {
	if (a.size() != b.size()) return false;
	for (std::size_t i = 0; i < a.size(); ++i) {
		if (std::tolower(static_cast<unsigned char>(a[i])) !=
		    std::tolower(static_cast<unsigned char>(b[i]))) {
			return false;
		}
	}
	return true;
}

bool validHeaderName(const std::string& name) {
	if (name.empty()) return false;
	for (std::size_t i = 0; i < name.size(); ++i) {
		unsigned char c = static_cast<unsigned char>(name[i]);
		if (c <= 32 || c >= 127 || c == ':') return false;
	}
	return true;
}

bool validHeaderValue(const std::string& value) {
	for (std::size_t i = 0; i < value.size(); ++i) {
		unsigned char c = static_cast<unsigned char>(value[i]);
		if ((c < 32 && c != '\t') || c == 127) return false;
	}
	return true;
}
} // namespace

HttpResponse::HttpResponse(int code) : status(code) {}

void HttpResponse::setHeader(const std::string& name,
                             const std::string& value) {
	bool replaced = false;
	HeaderList updated;
	updated.reserve(headers.size() + 1);
	for (std::size_t i = 0; i < headers.size(); ++i) {
		if (headerNameEquals(headers[i].first, name)) {
			if (!replaced) {
				updated.push_back(std::make_pair(name, value));
				replaced = true;
			}
		} else {
			updated.push_back(headers[i]);
		}
	}
	if (!replaced) updated.push_back(std::make_pair(name, value));
	headers.swap(updated);
}

void HttpResponse::addHeader(const std::string& name,
                             const std::string& value) {
	headers.push_back(std::make_pair(name, value));
}

void HttpResponse::removeHeader(const std::string& name) {
	HeaderList updated;
	updated.reserve(headers.size());
	for (std::size_t i = 0; i < headers.size(); ++i) {
		if (!headerNameEquals(headers[i].first, name))
			updated.push_back(headers[i]);
	}
	headers.swap(updated);
}

bool HttpResponse::hasHeader(const std::string& name) const {
	for (std::size_t i = 0; i < headers.size(); ++i) {
		if (headerNameEquals(headers[i].first, name)) return true;
	}
	return false;
}

std::string HttpResponse::getHeader(const std::string& name) const {
	for (std::size_t i = 0; i < headers.size(); ++i) {
		if (headerNameEquals(headers[i].first, name)) return headers[i].second;
	}
	return "";
}

std::vector<std::string>
HttpResponse::getHeaders(const std::string& name) const {
	std::vector<std::string> values;
	for (std::size_t i = 0; i < headers.size(); ++i) {
		if (headerNameEquals(headers[i].first, name))
			values.push_back(headers[i].second);
	}
	return values;
}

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
	const bool noBody =
	    (status >= 100 && status < 200) || status == 204 || status == 304;
	std::string out;
	out.reserve(128 + headers.size() * 48 +
	            ((!head && !noBody) ? body.size() : 0));
	out += "HTTP/1.1 ";
	out += Utils::toString(status);
	out += ' ';
	out += reason(status);
	out += "\r\n";
	for (std::size_t i = 0; i < headers.size(); ++i) {
		if (!validHeaderName(headers[i].first) ||
		    !validHeaderValue(headers[i].second)) {
			throw std::runtime_error("Invalid response header");
		}
		if (!headerNameEquals(headers[i].first, "content-length")) {
			out += headers[i].first;
			out += ": ";
			out += headers[i].second;
			out += "\r\n";
		}
	}
	if (!noBody) {
		out += "Content-Length: ";
		out += Utils::toString(body.size());
		out += "\r\n";
	}
	out += "\r\n";
	if (!head && !noBody) out += body;
	return out;
}
