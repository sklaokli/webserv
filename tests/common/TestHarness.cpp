#include "common/TestHarness.hpp"
#include "utils/Utils.hpp"
#include <cstdio>
#include <dirent.h>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace TestHarness {

namespace {

int gPassed = 0;
int gFailed = 0;
bool gDetails = false;
std::size_t gNameWidth = 26;
std::size_t gLabelWidth = 24;
std::string gCaseName;
int gCasePassed = 0;
int gCaseTotal = 0;
std::vector<std::string> gCaseFailures;

} // namespace

bool parseArgs(int argc, char** argv) {
	if (argc == 2) {
		const std::string arg = argv[1];
		if (arg == "--details" || arg == "--verbose") {
			gDetails = true;
			return true;
		}
		if (arg == "--compact" || arg == "--named") {
			gDetails = false;
			return true;
		}
		std::cerr << "Usage: " << argv[0] << " [--compact|--details]\n";
		return false;
	}
	if (argc > 2) {
		std::cerr << "Usage: " << argv[0] << " [--compact|--details]\n";
		return false;
	}
	return true;
}

void beginSuite(const std::string& title, std::size_t nameWidth,
                std::size_t labelWidth) {
	gPassed = 0;
	gFailed = 0;
	gNameWidth = nameWidth;
	gLabelWidth = labelWidth;
	std::cout << "[" << title << "]\n\n";
}

void beginCase(const std::string& name) {
	gCaseName = name;
	gCasePassed = 0;
	gCaseTotal = 0;
	gCaseFailures.clear();
	if (gDetails) {
		std::cout << name << "\n  Checks\n";
	}
}

void endCase() {
	if (gDetails) {
		std::cout << "\n";
		return;
	}
	const std::string ratio =
	    Utils::toString(gCasePassed) + "/" + Utils::toString(gCaseTotal);
	const char* marker = (gCasePassed == gCaseTotal) ? "[OK]" : "[KO]";
	std::cout << std::left << std::setw(static_cast<int>(gNameWidth))
	          << gCaseName << "  " << std::right << std::setw(5) << ratio
	          << "  " << marker << "\n";
	for (std::size_t i = 0; i < gCaseFailures.size(); ++i) {
		std::cout << gCaseFailures[i] << "\n";
	}
}

void report(bool ok, const std::string& label, const std::string& expected,
            const std::string& actual) {
	++gCaseTotal;
	if (ok) {
		++gPassed;
		++gCasePassed;
	} else {
		++gFailed;
	}
	const char* marker = ok ? "[OK]" : "[KO]";
	if (!gDetails) {
		if (!ok) {
			gCaseFailures.push_back("  [KO] " + label + " (expected: " +
			                        expected + ", actual: " + actual + ")");
		}
		return;
	}
	std::size_t width = gLabelWidth;
	if (label.size() > width) width = label.size();
	std::cout << "    " << marker << " " << std::left
	          << std::setw(static_cast<int>(width)) << label
	          << "  expected: " << expected << "\n"
	          << std::string(width + 11, ' ') << "actual:   " << actual << "\n";
}

void checkBool(bool actual, bool expected, const std::string& label) {
	report(actual == expected, label, expected ? "true" : "false",
	       actual ? "true" : "false");
}

void checkInt(int actual, int expected, const std::string& label) {
	report(actual == expected, label, Utils::toString(expected),
	       Utils::toString(actual));
}

void checkStr(const std::string& actual, const std::string& expected,
              const std::string& label) {
	report(actual == expected, label, expected, actual);
}

void checkContains(const std::string& haystack, const std::string& needle,
                   const std::string& label) {
	report(haystack.find(needle) != std::string::npos, label,
	       "contains '" + needle + "'",
	       haystack.size() > 80 ? haystack.substr(0, 80) + "..." : haystack);
}

void checkNotContains(const std::string& haystack, const std::string& needle,
                      const std::string& label) {
	report(haystack.find(needle) == std::string::npos, label,
	       "omits '" + needle + "'",
	       haystack.size() > 80 ? haystack.substr(0, 80) + "..." : haystack);
}

int finishSuite() {
	if (!gDetails) std::cout << "\n";
	std::cout << gPassed << " OK, " << gFailed << " KO\n";
	return gFailed == 0 ? 0 : 1;
}

void makeDir(const std::string& path) {
	if (mkdir(path.c_str(), 0755) != 0)
		throw std::runtime_error("mkdir failed: " + path);
}

void copyTree(const std::string& src, const std::string& dst) {
	struct stat info;
	if (lstat(src.c_str(), &info) != 0)
		throw std::runtime_error("copyTree stat failed: " + src);
	if (S_ISDIR(info.st_mode)) {
		makeDir(dst);
		DIR* dir = opendir(src.c_str());
		if (dir == NULL)
			throw std::runtime_error("copyTree opendir failed: " + src);
		struct dirent* entry;
		while ((entry = readdir(dir)) != NULL) {
			const std::string name = entry->d_name;
			if (name == "." || name == ".." || name == ".gitkeep") continue;
			copyTree(src + "/" + name, dst + "/" + name);
		}
		closedir(dir);
	} else if (S_ISREG(info.st_mode)) {
		writeBytes(dst, readBytes(src));
	}
}

void writeBytes(const std::string& path, const std::string& data) {
	std::ofstream out(path.c_str(), std::ios::out | std::ios::binary);
	if (!out) throw std::runtime_error("writeBytes failed: " + path);
	out.write(data.data(), static_cast<std::streamsize>(data.size()));
	out.close();
	if (out.fail())
		throw std::runtime_error("writeBytes close failed: " + path);
}

std::string readBytes(const std::string& path) {
	std::ifstream in(path.c_str(), std::ios::in | std::ios::binary);
	if (!in) return "";
	std::ostringstream out;
	out << in.rdbuf();
	return out.str();
}

bool pathExists(const std::string& path) {
	struct stat info;
	return lstat(path.c_str(), &info) == 0;
}

void removeTree(const std::string& path) {
	struct stat info;
	if (lstat(path.c_str(), &info) != 0) return;
	if (S_ISDIR(info.st_mode)) {
		chmod(path.c_str(), 0700);
		DIR* dir = opendir(path.c_str());
		if (dir != NULL) {
			struct dirent* entry;
			while ((entry = readdir(dir)) != NULL) {
				std::string name = entry->d_name;
				if (name == "." || name == "..") continue;
				removeTree(path + "/" + name);
			}
			closedir(dir);
		}
		rmdir(path.c_str());
	} else {
		chmod(path.c_str(), 0600);
		std::remove(path.c_str());
	}
}

int countOpenFds() {
	DIR* dir = opendir("/proc/self/fd");
	if (dir == NULL) return -1;
	int count = 0;
	struct dirent* entry;
	while ((entry = readdir(dir)) != NULL) {
		std::string name = entry->d_name;
		if (name != "." && name != "..") ++count;
	}
	closedir(dir);
	return count;
}

std::string renderTemplate(const std::string& templatePath,
                           const std::map<std::string, std::string>& vars) {
	std::ifstream in(templatePath.c_str(), std::ios::in | std::ios::binary);
	if (!in) throw std::runtime_error("renderTemplate failed: " + templatePath);
	std::ostringstream buffer;
	buffer << in.rdbuf();
	std::string text = buffer.str();
	for (std::map<std::string, std::string>::const_iterator it = vars.begin();
	     it != vars.end(); ++it) {
		const std::string token = "{{" + it->first + "}}";
		std::size_t pos = 0;
		while ((pos = text.find(token, pos)) != std::string::npos) {
			text.replace(pos, token.size(), it->second);
			pos += it->second.size();
		}
	}
	return text;
}

} // namespace TestHarness
