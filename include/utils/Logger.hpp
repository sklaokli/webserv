#ifndef LOGGER_HPP
#define LOGGER_HPP

#include <string>

namespace Logger {
enum Level { DEBUG, INFO, WARNING, ERROR };

void setLogLevel(Level);
bool isEnabled(Level);
void log(Level, const std::string&);
void debug(const std::string&);
void info(const std::string&);
void warning(const std::string&);
void error(const std::string&);
}

#endif
