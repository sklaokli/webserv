#include "config/ServerConfig.hpp"
#include "utils/Utils.hpp"
#include <cstddef>

const int ServerConfig::Ports::MIN;
const int ServerConfig::Ports::MAX;
const int ServerConfig::StatusCodes::MIN;
const int ServerConfig::StatusCodes::MAX;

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

size_t ServerConfig::getClientMaxBodySize() const {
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

void ServerConfig::setClientMaxBodySize(size_t size) {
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
	size_t longestMatchLen = 0;
	std::string normUri = Utils::normalizePath(uri);

	for (std::vector<LocationConfig>::const_iterator it = _locations.begin();
	     it != _locations.end(); ++it) {
		std::string normLoc = it->getPath();
		if (normUri == normLoc) {
			if (normLoc.length() >= longestMatchLen) {
				longestMatchLen = normLoc.length();
				bestMatch = &(*it);
			}
		} else if (normLoc == "/") {
			if (1 >= longestMatchLen) {
				longestMatchLen = 1;
				bestMatch = &(*it);
			}
		} else if (normUri.find(normLoc) == 0) {
			if (normUri.length() > normLoc.length() &&
			    normUri[normLoc.length()] == '/') {
				if (normLoc.length() >= longestMatchLen) {
					longestMatchLen = normLoc.length();
					bestMatch = &(*it);
				}
			}
		}
	}
	return bestMatch;
}
