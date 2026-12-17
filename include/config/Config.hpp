#ifndef CONFIG_HPP
#define CONFIG_HPP

#include "config/LocationConfig.hpp"
#include "config/ServerConfig.hpp"
#include <string>
#include <vector>

class Config {
public:
	static Config load(const std::string& path);
	const std::string& getPath() const;
	const std::vector<ServerConfig>& getServers() const;

	void dump() const;

private:
	explicit Config(const std::string& path);
	void markDefaultServers();
	static void dumpLocation(const LocationConfig&);

	std::string _path;
	std::vector<ServerConfig> _servers;
};

#endif
