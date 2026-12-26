#ifndef TESTHARNESS_HPP
#define TESTHARNESS_HPP

#include <cstddef>
#include <map>
#include <string>

namespace TestHarness {

bool parseArgs(int argc, char** argv);
void beginSuite(const std::string& title, std::size_t nameWidth,
                std::size_t labelWidth);
void beginCase(const std::string& name);
void endCase();
void report(bool ok, const std::string& label, const std::string& expected,
            const std::string& actual);

void checkBool(bool actual, bool expected, const std::string& label);
void checkInt(int actual, int expected, const std::string& label);
void checkStr(const std::string& actual, const std::string& expected,
              const std::string& label);
void checkContains(const std::string& haystack, const std::string& needle,
                   const std::string& label);
void checkNotContains(const std::string& haystack, const std::string& needle,
                      const std::string& label);

int finishSuite();

void makeDir(const std::string& path);
void copyTree(const std::string& src, const std::string& dst);
void writeBytes(const std::string& path, const std::string& data);
std::string readBytes(const std::string& path);
bool pathExists(const std::string& path);
void removeTree(const std::string& path);
int countOpenFds();
std::string renderTemplate(const std::string& templatePath,
                           const std::map<std::string, std::string>& vars);

} // namespace TestHarness

#endif
