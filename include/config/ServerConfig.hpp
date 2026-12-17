#ifndef SERVERCONFIG_HPP
#define SERVERCONFIG_HPP

#include "config/LocationConfig.hpp"
#include <cstddef>
#include <map>
#include <string>
#include <vector>

class ServerConfig {
public:
	typedef std::map<int, std::string> ErrorPageMap;

	ServerConfig();

	const std::string& getHost() const;
	int getPort() const;
	std::string getEndpoint() const;
	const std::vector<std::string>& getServerNames() const;
	std::size_t getClientMaxBodySize() const;
	const std::string& getRoot() const;
	const std::string& getIndex() const;
	const ErrorPageMap& getErrorPages() const;
	const std::vector<LocationConfig>& getLocations() const;
	bool isDefault() const;

	void setHost(const std::string&);
	void setPort(int);
	void addServerName(const std::string&);
	void setClientMaxBodySize(std::size_t);
	void setRoot(const std::string&);
	void setIndex(const std::string&);
	void addErrorPage(int, const std::string&);
	void addLocation(const LocationConfig&);
	void setDefault(bool);

	std::string getErrorPage(int) const;
	const LocationConfig* findLocation(const std::string&) const;

	static bool isValidPort(int);
	static bool isValidErrorCode(int);

private:
	enum {
		MIN_PORT = 1,
		MAX_PORT = 65535,
		MIN_ERROR_CODE = 300,
		MAX_ERROR_CODE = 599
	};

	std::string _host;
	int _port;
	std::vector<std::string> _serverNames;
	std::size_t _clientMaxBodySize;
	std::string _root;
	std::string _index;
	ErrorPageMap _errorPages;
	std::vector<LocationConfig> _locations;
	bool _isDefault;
};

#endif
