#include "utils/Logger.hpp"
#include <ctime>
#include <iostream>

#define RESET "\033[0m"
#define RED "\033[31m"
#define GREEN "\033[32m"
#define YELLOW "\033[33m"
#define CYAN "\033[36m"
#define WHITE "\033[37m"

Logger::Level Logger::_currentLevel = Logger::INFO;

void Logger::setLogLevel(Level level) {
	_currentLevel = level;
}

void Logger::log(Level level, const std::string& message) {
	if (level < _currentLevel) return;

	const char* color = WHITE;
	const char* tag = "LOG";

	switch (level) {
		case DEBUG:
			color = CYAN;
			tag = "DEBUG";
			break;
		case INFO:
			color = GREEN;
			tag = "INFO";
			break;
		case WARNING:
			color = YELLOW;
			tag = "WARN";
			break;
		case ERROR:
			color = RED;
			tag = "ERROR";
			break;
	}

	std::time_t now = std::time(NULL);
	std::tm* t = std::localtime(&now);
	char buffer[32];
	std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", t);

	std::ostream& out = (level == ERROR) ? std::cerr : std::cout;

	out << "[" << buffer << "] " << color << "[" << tag << "]" << RESET << " "
	    << message << std::endl;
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
