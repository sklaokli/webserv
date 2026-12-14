#include "utils/Utils.hpp"
#include <cctype>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <sys/stat.h>

std::string Utils::readFile(const std::string& path) {
	struct stat st;
	if (stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
		throw std::runtime_error("Path is a directory: " + path);
	}
	std::ifstream file(path.c_str());
	if (!file.is_open()) {
		throw std::runtime_error("Unable to open file: " + path);
	}
	std::ostringstream ss;
	ss << file.rdbuf();
	return ss.str();
}

std::string Utils::normalizePath(const std::string& path) {
	if (path.empty()) return "/";
	std::string res;
	for (size_t i = 0; i < path.length(); ++i) {
		if (path[i] == '/' && !res.empty() && res[res.length() - 1] == '/')
			continue;
		res += path[i];
	}
	if (res.length() > 1 && res[res.length() - 1] == '/')
		res.erase(res.length() - 1);
	return res;
}

std::string Utils::join(
    const std::vector<std::string>& vec, const std::string& delim) {
	std::string res;
	for (std::vector<std::string>::const_iterator it = vec.begin();
	     it != vec.end(); ++it) {
		if (it != vec.begin()) res += delim;
		res += *it;
	}
	return res;
}

int Utils::toInt(const std::string& str) {
	if (str.empty()) {
		throw std::runtime_error("Empty integer string");
	}
	for (size_t i = 0; i < str.length(); ++i) {
		if (i == 0 && (str[i] == '+' || str[i] == '-')) {
			if (str.length() == 1)
				throw std::runtime_error("Invalid integer: '" + str + "'");
			continue;
		}
		if (!std::isdigit(static_cast<unsigned char>(str[i]))) {
			throw std::runtime_error("Invalid integer: '" + str + "'");
		}
	}
	std::istringstream iss(str);
	int value;
	if (!(iss >> value) || !iss.eof()) {
		throw std::runtime_error("Invalid integer: '" + str + "'");
	}
	return value;
}

size_t Utils::parseSize(const std::string& value) {
	if (value.empty()) {
		throw std::runtime_error("Empty size string");
	}
	size_t end = value.size();
	size_t multiplier = 1;
	const char suffix = value[end - 1];
	if (suffix == 'k' || suffix == 'K') {
		multiplier = 1024;
		--end;
	} else if (suffix == 'm' || suffix == 'M') {
		multiplier = 1024 * 1024;
		--end;
	} else if (suffix == 'g' || suffix == 'G') {
		multiplier = 1024 * 1024 * 1024;
		--end;
	}
	if (end == 0) {
		throw std::runtime_error("Invalid size: '" + value + "'");
	}

	const size_t maximum = std::numeric_limits<size_t>::max() / multiplier;
	size_t size = 0;
	for (size_t i = 0; i < end; ++i) {
		if (value[i] < '0' || value[i] > '9') {
			throw std::runtime_error("Invalid character in size: '" + value + "'");
		}
		const size_t digit = static_cast<size_t>(value[i] - '0');
		if (size > maximum / 10 || (size == maximum / 10 && digit > maximum % 10)) {
			throw std::runtime_error("Size value causes integer overflow: '" + value + "'");
		}
		size = size * 10 + digit;
	}
	return size * multiplier;
}

Utils::Utils() {}

Utils::Utils(const Utils& other) {
	(void)other;
}

Utils& Utils::operator=(const Utils& other) {
	(void)other;
	return *this;
}

Utils::~Utils() {}
