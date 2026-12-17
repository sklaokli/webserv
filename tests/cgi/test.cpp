#include "cgi/CgiHandler.hpp"
#include "utils/Utils.hpp"
#include <cstddef>
#include <cstdlib>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <signal.h>
#include <string>
#include <sys/epoll.h>
#include <sys/wait.h>
#include <unistd.h>

static int gPassed = 0;
static int gFailed = 0;
static bool gDetails = false;
static std::size_t gNameWidth = 22;
static std::string gOkMarker = "[OK]";
static std::string gKoMarker = "[KO]";

static void initColors() {
	if (!isatty(STDOUT_FILENO)) return;
	const char* noColor = std::getenv("NO_COLOR");
	if (noColor != NULL && noColor[0] != '\0') return;
	const char* term = std::getenv("TERM");
	if (term != NULL && std::string(term) == "dumb") return;
	gOkMarker = "\033[32m[OK]\033[0m";
	gKoMarker = "\033[31m[KO]\033[0m";
}

static void beginCase(const std::string& name) {
	if (gDetails) {
		std::cout << name << "\n  Checks\n";
	} else {
		std::cout << std::left << std::setw(static_cast<int>(gNameWidth))
		          << name;
	}
}

static void endCase() {
	std::cout << "\n";
	if (gDetails) std::cout << "\n";
}

static void report(bool ok, const std::string& label,
                   const std::string& expected, const std::string& actual) {
	if (ok) {
		++gPassed;
	} else {
		++gFailed;
	}
	const std::string& marker = ok ? gOkMarker : gKoMarker;
	if (!gDetails) {
		std::cout << "  " << marker;
		return;
	}
	std::size_t width = 21;
	if (label.size() > width) width = label.size();
	std::cout << "    " << marker << " " << std::left
	          << std::setw(static_cast<int>(width)) << label
	          << "  expected: " << expected << "\n"
	          << std::string(width + 11, ' ') << "actual:   " << actual << "\n";
}

static void checkBool(bool actual, bool expected, const std::string& label) {
	report(actual == expected, label, expected ? "true" : "false",
	       actual ? "true" : "false");
}

static void checkStr(const std::string& actual, const std::string& expected,
                     const std::string& label) {
	report(actual == expected, label, expected, actual);
}

static void checkInt(int actual, int expected, const std::string& label) {
	report(actual == expected, label, Utils::toString(expected),
	       Utils::toString(actual));
}

static bool runCgi(CgiHandler& handler, const std::string& interpreter,
                   const CgiHandler::Request& request, int timeoutSeconds,
                   bool& timedOut) {
	timedOut = false;
	handler.start(interpreter, request);

	const int epollFd = epoll_create(1);
	if (epollFd < 0) {
		handler.terminate();
		return false;
	}

	const int stdinFd = handler.getStdinFd();
	const int stdoutFd = handler.getStdoutFd();
	if (stdinFd >= 0) {
		struct epoll_event ev;
		ev.events = EPOLLOUT;
		ev.data.fd = stdinFd;
		epoll_ctl(epollFd, EPOLL_CTL_ADD, stdinFd, &ev);
	}
	if (stdoutFd >= 0) {
		struct epoll_event ev;
		ev.events = EPOLLIN;
		ev.data.fd = stdoutFd;
		epoll_ctl(epollFd, EPOLL_CTL_ADD, stdoutFd, &ev);
	}

	struct epoll_event events[4];
	while (!handler.isFinished()) {
		if (handler.hasTimedOut(std::time(NULL), timeoutSeconds)) {
			timedOut = true;
			handler.terminate();
			break;
		}
		const int ready = epoll_wait(epollFd, events, 4, 100);
		for (int i = 0; i < ready; ++i) {
			const int fd = events[i].data.fd;
			if (fd == handler.getStdinFd()) {
				handler.writeInput();
			} else if (fd == handler.getStdoutFd()) {
				handler.readOutput();
			}
		}
	}

	close(epollFd);
	return true;
}

static std::string findHeader(const CgiHandler::HeaderList& headers,
                              const std::string& name) {
	for (std::size_t i = 0; i < headers.size(); ++i) {
		if (headers[i].first == name) return headers[i].second;
	}
	return "";
}

static int countHeader(const CgiHandler::HeaderList& headers,
                       const std::string& name) {
	int count = 0;
	for (std::size_t i = 0; i < headers.size(); ++i) {
		if (headers[i].first == name) ++count;
	}
	return count;
}

static void testGetAndHeaders() {
	beginCase("get_and_headers");
	CgiHandler handler;
	CgiHandler::Request request;
	request.method = "GET";
	request.queryString = "a=1&b=2";
	request.scriptFilename = "tests/cgi/scripts/hello.py";
	request.scriptName = "/cgi-bin/hello.py";
	request.remoteAddr = "127.0.0.1";
	request.serverName = "localhost";
	request.serverPort = 8080;
	request.headers.push_back(std::make_pair("X-Token", "secret"));

	bool timedOut = false;
	checkBool(runCgi(handler, "/usr/bin/python3", request, 5, timedOut), true,
	          "run succeeds");
	checkBool(timedOut, false, "timed out");
	const CgiHandler::Response response = handler.buildResponse();
	checkInt(response.statusCode, 201, "status code");
	checkStr(response.statusReason, "Created", "status reason");
	checkStr(findHeader(response.headers, "Content-Type"), "text/plain",
	         "Content-Type");
	checkStr(findHeader(response.headers, "X-Custom"), "hello", "X-Custom");
	checkInt(countHeader(response.headers, "Set-Cookie"), 2,
	         "Set-Cookie count");
	const std::string expectedBody =
	    "method=GET\nquery=a=1&b=2\ntoken=secret\nremote=127.0.0.1\nport=8080";
	checkBool(response.body == expectedBody, true, "env vars in body");
	endCase();
}

static void testLargeBodyNoDeadlock() {
	beginCase("large_body_no_deadlock");
	CgiHandler handler;
	CgiHandler::Request request;
	request.method = "POST";
	request.scriptFilename = "tests/cgi/scripts/echo.py";
	request.contentType = "application/octet-stream";
	const std::size_t payloadSize = 1500000;
	request.body.assign(payloadSize, 'Z');

	bool timedOut = false;
	checkBool(runCgi(handler, "/usr/bin/python3", request, 5, timedOut), true,
	          "run succeeds");
	checkBool(timedOut, false, "deadlocked");
	const CgiHandler::Response response = handler.buildResponse();
	checkInt(response.statusCode, 200, "status code");
	checkStr(findHeader(response.headers, "X-Content-Length"),
	         Utils::toString(payloadSize), "CONTENT_LENGTH");
	checkBool(response.body.size() == payloadSize &&
	              response.body == request.body,
	          true, "1.5MB body intact");
	endCase();
}

static void testRelativePathChdir() {
	beginCase("relative_path_chdir");
	CgiHandler handler;
	CgiHandler::Request request;
	request.method = "GET";
	request.scriptFilename = "tests/cgi/scripts/relative.py";

	bool timedOut = false;
	checkBool(runCgi(handler, "/usr/bin/python3", request, 5, timedOut), true,
	          "run succeeds");
	const CgiHandler::Response response = handler.buildResponse();
	checkBool(response.statusCode == 200 && response.body == "relative-ok",
	          true, "reads sibling file");
	endCase();
}

static void testShellInterpreter() {
	beginCase("shell_interpreter");
	CgiHandler handler;
	CgiHandler::Request request;
	request.method = "GET";
	request.queryString = "42";
	request.scriptFilename = "tests/cgi/scripts/hello.sh";

	bool timedOut = false;
	checkBool(runCgi(handler, "/bin/sh", request, 5, timedOut), true,
	          "run succeeds");
	const CgiHandler::Response response = handler.buildResponse();
	checkBool(response.statusCode == 200 && response.body == "shell-ok:42",
	          true, "output matches");
	endCase();
}

static void testBadOutput() {
	beginCase("bad_output");
	CgiHandler handler;
	CgiHandler::Request request;
	request.method = "GET";
	request.scriptFilename = "tests/cgi/scripts/bad_output.py";
	bool timedOut = false;
	runCgi(handler, "/usr/bin/python3", request, 5, timedOut);
	checkInt(handler.buildResponse().statusCode, 502, "status code");
	endCase();
}

static void testBadInterpreter() {
	beginCase("bad_interpreter");
	CgiHandler handler;
	CgiHandler::Request request;
	request.method = "GET";
	request.scriptFilename = "tests/cgi/scripts/hello.py";
	bool timedOut = false;
	runCgi(handler, "/nonexistent/interpreter", request, 5, timedOut);
	checkInt(handler.buildResponse().statusCode, 502, "status code");
	endCase();
}

static void testTimeoutAndNoZombie() {
	beginCase("timeout_and_no_zombie");
	pid_t childPid = -1;
	{
		CgiHandler handler;
		CgiHandler::Request request;
		request.method = "GET";
		request.scriptFilename = "tests/cgi/scripts/infinite.py";
		handler.start("/usr/bin/python3", request);
		childPid = handler.getPid();
		const int epollFd = epoll_create(1);
		struct epoll_event ev;
		ev.events = EPOLLIN;
		ev.data.fd = handler.getStdoutFd();
		epoll_ctl(epollFd, EPOLL_CTL_ADD, handler.getStdoutFd(), &ev);

		bool timedOut = false;
		struct epoll_event events[2];
		while (!handler.isFinished()) {
			if (handler.hasTimedOut(std::time(NULL), 1)) {
				timedOut = true;
				handler.terminate();
				break;
			}
			epoll_wait(epollFd, events, 2, 100);
		}
		close(epollFd);
		checkBool(timedOut, true, "timed out after 1s");
		checkInt(static_cast<int>(handler.getPid()), -1, "pid cleared");
		checkInt(handler.getStdoutFd(), -1, "stdout closed");
	}
	int status = 0;
	checkInt(static_cast<int>(waitpid(childPid, &status, WNOHANG)), -1,
	         "no zombie remains");
	endCase();
}

int main(int argc, char** argv) {
	if (argc == 2) {
		const std::string arg = argv[1];
		if (arg == "--details" || arg == "--verbose") {
			gDetails = true;
		} else if (arg != "--compact" && arg != "--named") {
			std::cerr << "Usage: " << argv[0] << " [--compact|--details]\n";
			return 2;
		}
	} else if (argc > 2) {
		std::cerr << "Usage: " << argv[0] << " [--compact|--details]\n";
		return 2;
	}

	signal(SIGPIPE, SIG_IGN);
	initColors();

	std::cout << "[webserv cgi]\n\n";
	testGetAndHeaders();
	testLargeBodyNoDeadlock();
	testRelativePathChdir();
	testShellInterpreter();
	testBadOutput();
	testBadInterpreter();
	testTimeoutAndNoZombie();

	if (!gDetails) std::cout << "\n";
	std::cout << gPassed << " OK, " << gFailed << " KO\n";
	return gFailed == 0 ? 0 : 1;
}
