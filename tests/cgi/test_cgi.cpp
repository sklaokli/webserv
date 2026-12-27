#include "cgi/CgiHandler.hpp"
#include "cgi/CgiSession.hpp"
#include "common/TestHarness.hpp"
#include "config/Config.hpp"
#include "server/Server.hpp"
#include "utils/Logger.hpp"
#include "utils/Utils.hpp"
#include <csignal>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <map>
#include <netinet/in.h>
#include <stdexcept>
#include <string>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

using TestHarness::beginCase;
using TestHarness::checkBool;
using TestHarness::checkInt;
using TestHarness::checkStr;
using TestHarness::endCase;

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
	request.scriptFilename = "tests/cgi/fixtures/hello.py";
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
	request.scriptFilename = "tests/cgi/fixtures/echo.py";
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
	request.scriptFilename = "tests/cgi/fixtures/relative.py";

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
	request.scriptFilename = "tests/cgi/fixtures/hello.sh";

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
	request.scriptFilename = "tests/cgi/fixtures/bad_output.py";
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
	request.scriptFilename = "tests/cgi/fixtures/hello.py";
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
		request.scriptFilename = "tests/cgi/fixtures/infinite.py";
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

namespace {
struct CaptureListener : public ICgiListener {
	bool called;
	HttpResponse response;

	CaptureListener() : called(false), response() {}
	virtual void onCgiComplete(const HttpResponse& res) {
		called = true;
		response = res;
	}
};

int findFreePort() {
	int fd = ::socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0) throw std::runtime_error("socket failed");
	struct sockaddr_in addr;
	std::memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	addr.sin_port = 0;
	if (::bind(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) !=
	    0) {
		::close(fd);
		throw std::runtime_error("bind failed");
	}
	socklen_t len = sizeof(addr);
	if (::getsockname(fd, reinterpret_cast<struct sockaddr*>(&addr), &len) !=
	    0) {
		::close(fd);
		throw std::runtime_error("getsockname failed");
	}
	int port = static_cast<int>(ntohs(addr.sin_port));
	::close(fd);
	return port;
}

std::string writeServerConfig(int port) {
	const std::string path =
	    "/tmp/webserv_test_cgi_server_" + Utils::toString(::getpid()) + ".conf";
	std::map<std::string, std::string> vars;
	vars["PORT"] = Utils::toString(port);
	vars["ROOT"] = "tests/cgi/fixtures";
	TestHarness::writeBytes(
	    path,
	    TestHarness::renderTemplate("tests/cgi/fixtures/server.conf.in", vars));
	return path;
}
} // namespace

static void testValidateScriptSecurity() {
	beginCase("validate_script_security");
	std::string resolved;
	checkInt(
	    CgiHandler::validateScript("tests/cgi/fixtures", "/hello.py", resolved),
	    200, "valid regular script -> 200");
	checkStr(resolved, "tests/cgi/fixtures/hello.py", "resolved path matches");
	checkInt(CgiHandler::validateScript("tests/cgi/fixtures", "/missing.py",
	                                    resolved),
	         404, "missing script -> 404");
	checkInt(CgiHandler::validateScript("tests/cgi/fixtures", "/", resolved),
	         403, "directory target -> 403");

	const std::string tmpDir =
	    "/tmp/webserv_cgi_val_" + Utils::toString(::getpid());
	TestHarness::removeTree(tmpDir);
	TestHarness::makeDir(tmpDir);
	if (::symlink("tests/cgi/fixtures/hello.py",
	              (tmpDir + "/link.py").c_str()) == 0) {
		checkInt(CgiHandler::validateScript(tmpDir, "/link.py", resolved), 403,
		         "symlink script blocked 403");
	}
	TestHarness::removeTree(tmpDir);
	endCase();
}

static void testServerEpollCgiIo(Server& server, const ServerConfig& cfg) {
	beginCase("server_epoll_cgi_io");
	{
		CaptureListener listener;
		CgiSession session(server, cfg, &listener, 5);
		CgiHandler::Request request;
		request.method = "GET";
		request.queryString = "k=v";
		request.scriptFilename = "tests/cgi/fixtures/hello.py";
		request.scriptName = "/cgi-bin/hello.py";
		request.remoteAddr = "127.0.0.1";
		request.serverName = "localhost";
		request.serverPort = 8080;
		request.headers.push_back(std::make_pair("X-Token", "tok"));

		session.start("/usr/bin/python3", request);
		while (!listener.called) {
			server.pollOnce(50);
		}
		checkBool(listener.called, true, "GET callback invoked");
		checkInt(listener.response.status, 201, "GET status 201");
		checkInt(
		    static_cast<int>(listener.response.getHeaders("Set-Cookie").size()),
		    2, "multi Set-Cookie preserved");
		checkStr(listener.response.getHeader("Content-Type"), "text/plain",
		         "Content-Type preserved");
		checkStr(listener.response.getHeader("X-Custom"), "hello",
		         "X-Custom preserved");
	}
	{
		CaptureListener listener;
		CgiSession session(server, cfg, &listener, 5);
		CgiHandler::Request request;
		request.method = "POST";
		request.scriptFilename = "tests/cgi/fixtures/echo.py";
		request.contentType = "application/octet-stream";
		const std::size_t payloadSize = 1500000;
		request.body.assign(payloadSize, 'Q');

		session.start("/usr/bin/python3", request);
		while (!listener.called) {
			server.pollOnce(50);
		}
		checkInt(listener.response.status, 200, "1.5MB POST status 200");
		checkBool(listener.response.body.size() == payloadSize &&
		              listener.response.body == request.body,
		          true, "1.5MB POST echoed via Server epoll");
		checkInt(static_cast<int>(session.getPid()), -1,
		         "child pid reaped on completion");
	}
	endCase();
}

static void testServerEpollOversizeOutput(Server& server,
                                          const ServerConfig& cfg) {
	beginCase("server_epoll_oversize_502");
	pid_t childPid = -1;
	{
		CaptureListener listener;
		CgiSession session(server, cfg, &listener, 5);
		CgiHandler::Request request;
		request.method = "GET";
		request.scriptFilename = "tests/cgi/fixtures/oversize.py";

		session.start("/usr/bin/python3", request);
		childPid = session.getPid();
		const std::time_t deadline = std::time(NULL) + 5;
		while (!listener.called && std::time(NULL) < deadline) {
			server.pollOnce(50);
		}
		checkBool(listener.called, true, "oversize callback invoked");
		checkInt(listener.response.status, 502, "oversize output returns 502");
		checkInt(static_cast<int>(session.getPid()), -1,
		         "oversize child reaped");
	}
	int status = 0;
	checkInt(static_cast<int>(waitpid(childPid, &status, WNOHANG)), -1,
	         "no zombie after oversize 502");
	endCase();
}

static void testServerEpollTimeoutAndCancel(Server& server,
                                            const ServerConfig& cfg) {
	beginCase("server_epoll_timeout_504");
	pid_t childPid = -1;
	{
		CaptureListener listener;
		CgiSession session(server, cfg, &listener, 1);
		CgiHandler::Request request;
		request.method = "GET";
		request.scriptFilename = "tests/cgi/fixtures/infinite.py";

		session.start("/usr/bin/python3", request);
		childPid = session.getPid();
		const std::time_t deadline = std::time(NULL) + 4;
		while (!listener.called && std::time(NULL) < deadline) {
			server.pollOnce(100);
		}
		checkBool(listener.called, true, "timeout callback invoked");
		checkInt(listener.response.status, 504, "timeout returns 504");
		checkInt(static_cast<int>(session.getPid()), -1, "pid reaped");
	}
	int status = 0;
	checkInt(static_cast<int>(waitpid(childPid, &status, WNOHANG)), -1,
	         "no zombie after 504 timeout");
	endCase();

	beginCase("server_epoll_cancel");
	const int fdsBefore = TestHarness::countOpenFds();
	pid_t cancelPid = -1;
	{
		CaptureListener listener;
		CgiSession session(server, cfg, &listener, 5);
		CgiHandler::Request request;
		request.method = "GET";
		request.scriptFilename = "tests/cgi/fixtures/infinite.py";

		session.start("/usr/bin/python3", request);
		cancelPid = session.getPid();
		session.cancel();
		server.pollOnce(20);
		checkBool(listener.called, false, "cancel suppresses callback");
		checkInt(static_cast<int>(session.getPid()), -1, "cancel reaps child");
	}
	checkInt(static_cast<int>(waitpid(cancelPid, &status, WNOHANG)), -1,
	         "no zombie after cancel");
	checkInt(TestHarness::countOpenFds(), fdsBefore,
	         "no fd leaks after cancel");
	endCase();
}

int main(int argc, char** argv) {
	if (!TestHarness::parseArgs(argc, argv)) return 2;

	std::signal(SIGPIPE, SIG_IGN);
	Logger::setLogLevel(Logger::ERROR);

	TestHarness::beginSuite("webserv cgi", 25, 24);
	testGetAndHeaders();
	testLargeBodyNoDeadlock();
	testRelativePathChdir();
	testShellInterpreter();
	testBadOutput();
	testBadInterpreter();
	testTimeoutAndNoZombie();
	testValidateScriptSecurity();

	const std::string cfgPath = writeServerConfig(findFreePort());
	try {
		const Config config = Config::load(cfgPath);
		Server server(config);
		testServerEpollCgiIo(server, config.getServers()[0]);
		testServerEpollOversizeOutput(server, config.getServers()[0]);
		testServerEpollTimeoutAndCancel(server, config.getServers()[0]);
		server.shutdown();
	} catch (const std::exception& e) {
		std::remove(cfgPath.c_str());
		throw;
	}
	std::remove(cfgPath.c_str());

	return TestHarness::finishSuite();
}
