#include "config/Config.hpp"
#include "config/ConfigParser.hpp"
#include "utils/Logger.hpp"
#include "utils/Utils.hpp"
#include <cstddef>
#include <set>
#include <stdexcept>

Config::Config(const std::string& path) : _path(path), _servers() {}

Config Config::load(const std::string& path) {
	const std::string content = Utils::readFile(path);
	if (content.empty()) {
		throw std::runtime_error("Configuration file is empty: " + path);
	}
	Config config(path);
	try {
		config._servers = ConfigParser::parse(content);
		config.markDefaultServers();
	} catch (const std::runtime_error& error) {
		throw std::runtime_error(path + ": " + error.what());
	}
	return config;
}

void Config::markDefaultServers() {
	std::set<std::string> seenEndpoints;
	for (std::size_t i = 0; i < _servers.size(); ++i) {
		const bool isFirst =
		    seenEndpoints.insert(_servers[i].getEndpoint()).second;
		_servers[i].setDefault(isFirst);
	}
}

const std::string& Config::getPath() const {
	return _path;
}

const std::vector<ServerConfig>& Config::getServers() const {
	return _servers;
}

void Config::dumpLocation(const LocationConfig& location) {
	Logger::debug("    Location: " + location.getPath());
	Logger::debug("      Methods: " +
	              Utils::join(location.getAllowedMethods(), ", "));
	if (!location.getRoot().empty()) {
		Logger::debug("      Root: " + location.getRoot());
	}
	if (!location.getAlias().empty()) {
		Logger::debug("      Alias: " + location.getAlias());
	}
	Logger::debug("      Index: " + location.getIndex());
	Logger::debug("      Autoindex: " +
	              std::string(location.getAutoindex() ? "on" : "off"));
	Logger::debug("      Maximum body size: " +
	              Utils::toString(location.getClientMaxBodySize()) + " bytes");
	if (location.hasRedirect()) {
		Logger::debug(
		    "      Redirect: " + Utils::toString(location.getRedirectCode()) +
		    " -> " + location.getRedirectUrl());
	}
	if (location.getUploadEnable()) {
		Logger::debug("      Upload store: " + location.getUploadStore());
	}
	const LocationConfig::CgiMap& handlers = location.getCgiExt();
	for (LocationConfig::CgiMap::const_iterator it = handlers.begin();
	     it != handlers.end(); ++it) {
		Logger::debug("      CGI: " + it->first + " -> " + it->second);
	}
}

void Config::dump() const {
	if (!Logger::isEnabled(Logger::DEBUG)) return;
	Logger::debug("Configuration: " + _path);
	Logger::debug("Total virtual servers: " + Utils::toString(_servers.size()));
	for (std::size_t i = 0; i < _servers.size(); ++i) {
		const ServerConfig& server = _servers[i];
		Logger::debug("[Server " + Utils::toString(i) + "] " +
		              server.getEndpoint() +
		              (server.isDefault() ? " (default)" : ""));
		Logger::debug("  Names: " + Utils::join(server.getServerNames(), ", "));
		Logger::debug("  Root: " + server.getRoot());
		Logger::debug("  Index: " + server.getIndex());
		Logger::debug("  Maximum body size: " +
		              Utils::toString(server.getClientMaxBodySize()) +
		              " bytes");

		const ServerConfig::ErrorPageMap& pages = server.getErrorPages();
		for (ServerConfig::ErrorPageMap::const_iterator it = pages.begin();
		     it != pages.end(); ++it) {
			Logger::debug("  Error page " + Utils::toString(it->first) + ": " +
			              it->second);
		}

		const std::vector<LocationConfig>& locations = server.getLocations();
		for (std::size_t j = 0; j < locations.size(); ++j) {
			dumpLocation(locations[j]);
		}
	}
}
