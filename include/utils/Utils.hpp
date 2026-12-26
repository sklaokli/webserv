#ifndef UTILS_HPP
#define UTILS_HPP

#include <sstream>
#include <string>
#include <vector>

namespace Utils {
template <typename T> std::string toString(const T& value) {
	std::ostringstream oss;
	oss << value;
	return oss.str();
}
std::string readFile(const std::string&);
std::string normalizePath(const std::string&);
std::string join(const std::vector<std::string>&, const std::string&);
std::string toLower(const std::string&);
std::string trimWhitespace(const std::string&);
std::string fileExtension(const std::string&);
int toInt(const std::string&);
bool setNonBlockCloexec(int fd);
}

#endif
