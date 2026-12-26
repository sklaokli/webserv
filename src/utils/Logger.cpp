#include "utils/Logger.hpp"
#include <cstring>
#include <ctime>
#include <iostream>

static Logger::Level gCurrentLevel = Logger::INFO;

void Logger::setLogLevel(Level level) {
	gCurrentLevel = level;
}

bool Logger::isEnabled(Level level) {
	return level >= gCurrentLevel;
}

void Logger::log(Level level, const std::string& message) {
	if (!isEnabled(level)) return;

	const char* tag = "LOG";

	switch (level) {
		case DEBUG:
			tag = "DEBUG";
			break;
		case INFO:
			tag = "INFO";
			break;
		case WARNING:
			tag = "WARN";
			break;
		case ERROR:
			tag = "ERROR";
			break;
	}

	std::time_t now = std::time(NULL);
	std::tm* t = std::localtime(&now);
	char buffer[32];
	if (!t || !std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", t)) {
		std::strcpy(buffer, "0000-00-00 00:00:00");
	}

	std::ostream& out = (level == ERROR) ? std::cerr : std::cout;

	out << "[" << buffer << "] [" << tag << "] " << message << '\n';
	if (level == ERROR) out.flush();
}

void Logger::debug(const std::string& message) {
	log(DEBUG, message);
}

void Logger::info(const std::string& message) {
	log(INFO, message);
}

void Logger::warning(const std::string& message) {
	log(WARNING, message);
}

void Logger::error(const std::string& message) {
	log(ERROR, message);
}
