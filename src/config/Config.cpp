#include "config/Config.hpp"
#include "parser/Parser.hpp"
#include "utils/Logger.hpp"
#include "utils/Utils.hpp"
#include <map>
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
		config._servers = Parser::parse(content);
		config.validate();
	} catch (const std::runtime_error& error) {
		throw std::runtime_error(path + ": " + error.what());
	}
	return config;
}

void Config::validate() {
	if (_servers.empty()) {
		throw std::runtime_error("No server blocks found");
	}

	typedef std::set<std::string> Names;
	std::map<std::string, Names> namesByEndpoint;
	std::set<std::string> unnamedEndpoints;
	for (size_t i = 0; i < _servers.size(); ++i) {
		ServerConfig& server = _servers[i];
		const std::string endpoint = server.getEndpoint();
		std::pair<std::map<std::string, Names>::iterator, bool> entry =
		    namesByEndpoint.insert(std::make_pair(endpoint, Names()));
		server.setDefault(entry.second);

		const std::vector<std::string>& names = server.getServerNames();
		if (names.empty() && !unnamedEndpoints.insert(endpoint).second) {
			throw std::runtime_error("Duplicate unnamed server on " + endpoint);
		}
		for (size_t n = 0; n < names.size(); ++n) {
			if (!entry.first->second.insert(names[n]).second) {
				throw std::runtime_error("Duplicate server_name '" + names[n] +
				                         "' on " + endpoint);
			}
		}

		std::set<std::string> paths;
		const std::vector<LocationConfig>& locations = server.getLocations();
		for (size_t n = 0; n < locations.size(); ++n) {
			const LocationConfig& location = locations[n];
			const std::string& path = location.getPath();
			if (!paths.insert(path).second) {
				throw std::runtime_error("Duplicate location path '" + path +
				                         "' in server " + endpoint);
			}
			if (location.getUploadEnable() && location.getUploadStore().empty()) {
				throw std::runtime_error("Missing upload_store in location '" +
				                         path + "' on " + endpoint);
			}
		}
	}
}

const std::string& Config::getPath() const {
	return _path;
}

const std::vector<ServerConfig>& Config::getServers() const {
	return _servers;
}

static void dumpLocation(const LocationConfig& location) {
	Logger::debug("    Location: " + location.getPath());
	Logger::debug("      Methods: " +
	              Utils::join(location.getAllowedMethods(), ", "));
	Logger::debug("      Root: " + location.getRoot());
	if (!location.getAlias().empty()) {
		Logger::debug("      Alias: " + location.getAlias());
	}
	Logger::debug("      Index: " + location.getIndex());
	Logger::debug("      Autoindex: " +
	              std::string(location.getAutoindex() ? "on" : "off"));
	Logger::debug("      Maximum body size: " +
	              Utils::toString(location.getClientMaxBodySize()) + " bytes");
	if (location.hasRedirect()) {
		Logger::debug("      Redirect: " +
		              Utils::toString(location.getRedirectCode()) + " -> " +
		              location.getRedirectUrl());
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
	Logger::debug("Configuration: " + _path);
	Logger::debug("Total virtual servers: " + Utils::toString(_servers.size()));
	for (size_t i = 0; i < _servers.size(); ++i) {
		const ServerConfig& server = _servers[i];
		Logger::debug("[Server " + Utils::toString(i) + "] " +
		              server.getEndpoint() +
		              (server.isDefault() ? " (default)" : ""));
		Logger::debug("  Names: " + Utils::join(server.getServerNames(), ", "));
		Logger::debug("  Root: " + server.getRoot());
		Logger::debug("  Index: " + server.getIndex());
		Logger::debug("  Maximum body size: " +
		              Utils::toString(server.getClientMaxBodySize()) + " bytes");

		const ServerConfig::ErrorPageMap& pages = server.getErrorPages();
		for (ServerConfig::ErrorPageMap::const_iterator it = pages.begin();
		     it != pages.end(); ++it) {
			Logger::debug("  Error page " + Utils::toString(it->first) + ": " +
			              it->second);
		}

		const std::vector<LocationConfig>& locations = server.getLocations();
		for (size_t j = 0; j < locations.size(); ++j) {
			dumpLocation(locations[j]);
		}
	}
}
