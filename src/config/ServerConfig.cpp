#include "config/ServerConfig.hpp"
#include "utils/Utils.hpp"
#include <cstddef>

ServerConfig::ServerConfig()
    : _host("127.0.0.1")
    , _port(8080)
    , _serverNames()
    , _clientMaxBodySize(1048576)
    , _root("./www")
    , _index("index.html")
    , _errorPages()
    , _locations()
    , _isDefault(false) {}

const std::string& ServerConfig::getHost() const {
	return _host;
}

int ServerConfig::getPort() const {
	return _port;
}

std::string ServerConfig::getEndpoint() const {
	return _host + ":" + Utils::toString(_port);
}

const std::vector<std::string>& ServerConfig::getServerNames() const {
	return _serverNames;
}

std::size_t ServerConfig::getClientMaxBodySize() const {
	return _clientMaxBodySize;
}

const std::string& ServerConfig::getRoot() const {
	return _root;
}

const std::string& ServerConfig::getIndex() const {
	return _index;
}

const ServerConfig::ErrorPageMap& ServerConfig::getErrorPages() const {
	return _errorPages;
}

const std::vector<LocationConfig>& ServerConfig::getLocations() const {
	return _locations;
}

bool ServerConfig::isDefault() const {
	return _isDefault;
}

void ServerConfig::setDefault(bool isDefault) {
	_isDefault = isDefault;
}

void ServerConfig::setHost(const std::string& host) {
	_host = host;
}

void ServerConfig::setPort(int port) {
	_port = port;
}

void ServerConfig::addServerName(const std::string& name) {
	_serverNames.push_back(name);
}

void ServerConfig::setClientMaxBodySize(std::size_t size) {
	_clientMaxBodySize = size;
}

void ServerConfig::setRoot(const std::string& root) {
	_root = root;
}

void ServerConfig::setIndex(const std::string& index) {
	_index = index;
}

void ServerConfig::addErrorPage(int code, const std::string& uri) {
	_errorPages[code] = uri;
}

void ServerConfig::addLocation(const LocationConfig& location) {
	_locations.push_back(location);
}

std::string ServerConfig::getErrorPage(int code) const {
	ErrorPageMap::const_iterator it = _errorPages.find(code);
	if (it != _errorPages.end()) {
		return it->second;
	}
	return "";
}

const LocationConfig* ServerConfig::findLocation(const std::string& uri) const {
	const LocationConfig* bestMatch = NULL;
	std::size_t longestMatchLen = 0;
	const std::string normUri = Utils::normalizePath(uri);

	for (std::vector<LocationConfig>::const_iterator it = _locations.begin();
	     it != _locations.end(); ++it) {
		const std::string& normLoc = it->getPath();
		const bool matches =
		    normUri == normLoc || normLoc == "/" ||
		    (!normLoc.empty() && normUri.length() > normLoc.length() &&
		     normUri[normLoc.length()] == '/' &&
		     normUri.compare(0, normLoc.length(), normLoc) == 0);
		if (matches && normLoc.length() >= longestMatchLen) {
			longestMatchLen = normLoc.length();
			bestMatch = &(*it);
		}
	}
	return bestMatch;
}

bool ServerConfig::isValidPort(int port) {
	return port >= MIN_PORT && port <= MAX_PORT;
}

bool ServerConfig::isValidErrorCode(int code) {
	return code >= MIN_ERROR_CODE && code <= MAX_ERROR_CODE;
}
