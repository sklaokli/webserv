#include "config/Config.hpp"
#include "server/Server.hpp"
#include "utils/Logger.hpp"
#include "utils/Utils.hpp"
#include <exception>
#include <string>

static bool parseArgs(int argc, char** argv, std::string& filePath,
                      bool& testOnly) {
	filePath = "conf/default.conf";
	testOnly = false;
	bool configSet = false;
	bool debugSet = false;

	for (int i = 1; i < argc; ++i) {
		std::string arg = argv[i];
		if (arg == "--debug" || arg == "-d") {
			if (debugSet) {
				Logger::error("Duplicate option '" + arg + "'");
				return false;
			}
			Logger::setLogLevel(Logger::DEBUG);
			debugSet = true;
		} else if (arg == "--test" || arg == "-t") {
			if (testOnly) {
				Logger::error("Duplicate option '" + arg + "'");
				return false;
			}
			testOnly = true;
		} else if (!arg.empty() && arg[0] == '-') {
			Logger::error("Unknown option '" + arg + "'");
			return false;
		} else if (!configSet) {
			filePath = arg;
			configSet = true;
		} else {
			Logger::error("Too many arguments");
			return false;
		}
	}
	return true;
}

int main(int argc, char** argv) {
	std::string filePath;
	bool testOnly = false;
	if (!parseArgs(argc, argv, filePath, testOnly)) return 1;

	Logger::info("Starting webserv...");
	try {
		Logger::info("Loading configuration...");
		const Config config = Config::load(filePath);
		Logger::info("Loaded configuration: " + config.getPath());
		Logger::info("Loaded " + Utils::toString(config.getServers().size()) +
		             " virtual server(s)");
		config.dump();
		if (testOnly) return 0;

		Server webserv(config);
		webserv.run();

	} catch (const std::exception& e) {
		Logger::error(e.what());
		return 1;
	} catch (...) {
		Logger::error("Unknown crash occurred");
		return 1;
	}

	Logger::info("Stopping webserv...");
	return 0;
}
