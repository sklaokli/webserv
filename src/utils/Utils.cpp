#include "utils/Utils.hpp"
#include <cctype>
#include <cstddef>
#include <fcntl.h>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <sys/stat.h>

std::string Utils::readFile(const std::string& path) {
	static const std::size_t MAX_FILE_SIZE = 1024 * 1024;
	struct stat st;
	if (stat(path.c_str(), &st) == 0) {
		if (S_ISDIR(st.st_mode)) {
			throw std::runtime_error("Path is a directory: " + path);
		}
		if (!S_ISREG(st.st_mode)) {
			throw std::runtime_error("Not a regular file: " + path);
		}
		if (st.st_size < 0 ||
		    static_cast<std::size_t>(st.st_size) > MAX_FILE_SIZE) {
			throw std::runtime_error("File too large: " + path);
		}
	}
	std::ifstream file(path.c_str(), std::ios::binary);
	if (!file.is_open()) {
		throw std::runtime_error("Unable to open file: " + path);
	}
	std::ostringstream ss;
	ss << file.rdbuf();
	if (file.bad() || ss.bad()) {
		throw std::runtime_error("Unable to read file: " + path);
	}
	return ss.str();
}

std::string Utils::normalizePath(const std::string& path) {
	if (path.empty()) return "/";
	std::string res;
	for (std::size_t i = 0; i < path.length(); ++i) {
		if (path[i] == '/' && !res.empty() && res[res.length() - 1] == '/')
			continue;
		res += path[i];
	}
	if (res.length() > 1 && res[res.length() - 1] == '/')
		res.erase(res.length() - 1);
	return res;
}

std::string Utils::join(const std::vector<std::string>& vec,
                        const std::string& delim) {
	std::string res;
	for (std::vector<std::string>::const_iterator it = vec.begin();
	     it != vec.end(); ++it) {
		if (it != vec.begin()) res += delim;
		res += *it;
	}
	return res;
}

std::string Utils::toLower(const std::string& value) {
	std::string out = value;
	for (std::size_t i = 0; i < out.size(); ++i) {
		out[i] =
		    static_cast<char>(std::tolower(static_cast<unsigned char>(out[i])));
	}
	return out;
}

std::string Utils::trimWhitespace(const std::string& value) {
	const std::size_t first = value.find_first_not_of(" \t");
	if (first == std::string::npos) return "";
	return value.substr(first, value.find_last_not_of(" \t") - first + 1);
}

std::string Utils::fileExtension(const std::string& path) {
	const std::size_t slash = path.find_last_of('/');
	const std::size_t dot = path.find_last_of('.');
	if (dot == std::string::npos || dot + 1 >= path.size() ||
	    (slash != std::string::npos && dot <= slash + 1) ||
	    (slash == std::string::npos && dot == 0)) {
		return "";
	}
	return path.substr(dot);
}

int Utils::toInt(const std::string& str) {
	if (str.empty()) {
		throw std::runtime_error("Empty integer string");
	}
	for (std::size_t i = 0; i < str.length(); ++i) {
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

bool Utils::setNonBlockCloexec(int fd) {
	if (::fcntl(fd, F_SETFL, O_NONBLOCK) < 0) return false;
	if (::fcntl(fd, F_SETFD, FD_CLOEXEC) < 0) return false;
	return true;
}
