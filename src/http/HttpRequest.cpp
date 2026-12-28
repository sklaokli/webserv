#include "http/HttpRequest.hpp"
#include "config/ServerConfig.hpp"
#include "utils/Utils.hpp"

HttpRequest::HttpRequest()
    : _method()
    , _rawTarget()
    , _path()
    , _query()
    , _queryParams()
    , _version()
    , _headers()
    , _body()
    , _isChunked(false)
    , _hasContentLength(false)
    , _contentLength(0)
    , _keepAlive(false) {}

void HttpRequest::clear() {
	_method.clear();
	_rawTarget.clear();
	_path.clear();
	_query.clear();
	_queryParams.clear();
	_version.clear();
	_headers.clear();
	_body.clear();
	_isChunked = false;
	_hasContentLength = false;
	_contentLength = 0;
	_keepAlive = false;
}

const std::string& HttpRequest::getMethod() const {
	return _method;
}

const std::string& HttpRequest::getRawTarget() const {
	return _rawTarget;
}

const std::string& HttpRequest::getPath() const {
	return _path;
}

const std::string& HttpRequest::getQuery() const {
	return _query;
}

const HttpRequest::QueryMap& HttpRequest::getQueryParams() const {
	return _queryParams;
}

bool HttpRequest::hasQueryParam(const std::string& key) const {
	return _queryParams.find(key) != _queryParams.end();
}

std::string HttpRequest::getQueryParam(const std::string& key) const {
	QueryMap::const_iterator it = _queryParams.find(key);
	if (it == _queryParams.end()) return "";
	return it->second;
}

const std::string& HttpRequest::getVersion() const {
	return _version;
}

const HttpRequest::HeaderList& HttpRequest::getHeaders() const {
	return _headers;
}

bool HttpRequest::hasHeader(const std::string& name) const {
	const std::string lower = Utils::toLower(name);
	for (std::size_t i = 0; i < _headers.size(); ++i) {
		if (_headers[i].first == lower) return true;
	}
	return false;
}

std::string HttpRequest::getHeader(const std::string& name) const {
	const std::string lower = Utils::toLower(name);
	for (std::size_t i = 0; i < _headers.size(); ++i) {
		if (_headers[i].first == lower) return _headers[i].second;
	}
	return "";
}

std::string HttpRequest::getHost() const {
	return getHeader("host");
}

std::string HttpRequest::getHostName() const {
	const std::string host = Utils::toLower(getHost());
	if (host.empty()) return "";
	if (host[0] == '[') {
		const std::size_t closeBracket = host.find(']');
		if (closeBracket == std::string::npos) return host;
		return host.substr(0, closeBracket + 1);
	}
	const std::size_t colon = host.find(':');
	if (colon == std::string::npos) return host;
	return host.substr(0, colon);
}

std::string HttpRequest::getContentType() const {
	return getHeader("content-type");
}

const std::string& HttpRequest::getBody() const {
	return _body;
}

bool HttpRequest::isChunked() const {
	return _isChunked;
}

bool HttpRequest::hasContentLength() const {
	return _hasContentLength;
}

std::size_t HttpRequest::getContentLength() const {
	return _contentLength;
}

bool HttpRequest::shouldKeepAlive() const {
	return _keepAlive;
}

const ServerConfig* HttpRequest::selectVirtualHost(
    const std::vector<const ServerConfig*>& vhosts) const {
	if (vhosts.empty()) return NULL;
	const std::string hostName = getHostName();
	if (!hostName.empty()) {
		for (std::size_t i = 0; i < vhosts.size(); ++i) {
			const ServerConfig* cfg = vhosts[i];
			if (!cfg) continue;
			const std::vector<std::string>& names = cfg->getServerNames();
			for (std::size_t j = 0; j < names.size(); ++j) {
				if (Utils::toLower(names[j]) == hostName) return cfg;
			}
		}
	}
	const ServerConfig* firstNonNull = NULL;
	for (std::size_t i = 0; i < vhosts.size(); ++i) {
		const ServerConfig* cfg = vhosts[i];
		if (!cfg) continue;
		if (cfg->isDefault()) return cfg;
		if (!firstNonNull) firstNonNull = cfg;
	}
	return firstNonNull;
}

void HttpRequest::setMethod(const std::string& method) {
	_method = method;
}

void HttpRequest::setRawTarget(const std::string& rawTarget) {
	_rawTarget = rawTarget;
}

void HttpRequest::setPath(const std::string& path) {
	_path = path;
}

void HttpRequest::setQuery(const std::string& query) {
	_query = query;
}

void HttpRequest::setQueryParam(const std::string& key,
                                const std::string& value) {
	_queryParams[key] = value;
}

void HttpRequest::setVersion(const std::string& version) {
	_version = version;
}

void HttpRequest::setHeader(const std::string& name, const std::string& value) {
	const std::string lower = Utils::toLower(name);
	for (std::size_t i = 0; i < _headers.size(); ++i) {
		if (_headers[i].first == lower) {
			_headers[i].second = value;
			return;
		}
	}
	_headers.push_back(std::make_pair(lower, value));
}

void HttpRequest::appendHeader(const std::string& name,
                               const std::string& value,
                               const std::string& sep) {
	const std::string lower = Utils::toLower(name);
	for (std::size_t i = 0; i < _headers.size(); ++i) {
		if (_headers[i].first == lower) {
			_headers[i].second += sep;
			_headers[i].second += value;
			return;
		}
	}
	_headers.push_back(std::make_pair(lower, value));
}

void HttpRequest::appendBody(const char* data, std::size_t len) {
	if (data != NULL && len > 0) _body.append(data, len);
}

void HttpRequest::setChunked(bool chunked) {
	_isChunked = chunked;
}

void HttpRequest::setContentLength(std::size_t length) {
	_hasContentLength = true;
	_contentLength = length;
}

void HttpRequest::setKeepAlive(bool keepAlive) {
	_keepAlive = keepAlive;
}
