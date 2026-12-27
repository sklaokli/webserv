#include "common/TestHarness.hpp"
#include "config/Config.hpp"
#include "config/ServerConfig.hpp"
#include "server/Connection.hpp"
#include "server/ListenSocket.hpp"
#include "server/Server.hpp"
#include "utils/Logger.hpp"
#include "utils/Utils.hpp"
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <iostream>
#include <netinet/in.h>
#include <stdexcept>
#include <string>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>

using TestHarness::beginCase;
using TestHarness::checkBool;
using TestHarness::checkContains;
using TestHarness::checkInt;
using TestHarness::checkStr;
using TestHarness::endCase;

static int findFreePort() {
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

static std::string writeTempConfig(int port) {
	const std::string path =
	    "/tmp/webserv_test_connection_" + Utils::toString(::getpid()) + ".conf";
	std::map<std::string, std::string> vars;
	vars["PORT"] = Utils::toString(port);
	vars["ROOT"] = "tests/server/fixtures/www";
	TestHarness::writeBytes(
	    path, TestHarness::renderTemplate(
	              "tests/server/fixtures/connection.conf.in", vars));
	return path;
}

static void makeSocketPair(int sv[2]) {
	if (::socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0)
		throw std::runtime_error("socketpair failed");
	for (int i = 0; i < 2; ++i) {
		if (::fcntl(sv[i], F_SETFL, O_NONBLOCK) < 0 ||
		    ::fcntl(sv[i], F_SETFD, FD_CLOEXEC) < 0) {
			::close(sv[0]);
			::close(sv[1]);
			throw std::runtime_error("fcntl failed");
		}
	}
}

static std::string readAvailable(int fd) {
	std::string out;
	char buf[4096];
	for (;;) {
		ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
		if (n <= 0) {
			break;
		}
		out.append(buf, static_cast<std::size_t>(n));
	}
	return out;
}

static void testListenSocketOptionsAndConflict(Server& server,
                                               int existingPort) {
	beginCase("listen_socket_options");
	int port = findFreePort();
	ListenSocket listener(server, "127.0.0.1", port);

	int fd = listener.getFd();
	checkBool(fd >= 0, true, "valid listen fd");
	checkStr(listener.getEndpoint(), "127.0.0.1:" + Utils::toString(port),
	         "endpoint string");
	checkBool(listener.getDesiredEvents() == EPOLLIN, true,
	          "desired events EPOLLIN");
	checkBool(listener.isTimedOut(std::time(NULL) + 1000, 60), false,
	          "listener never times out");

	int reuse = 0;
	socklen_t reuseLen = sizeof(reuse);
	checkBool(::getsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, &reuseLen) ==
	                  0 &&
	              reuse != 0,
	          true, "SO_REUSEADDR set");

	int flFlags = ::fcntl(fd, F_GETFL, 0);
	checkBool(flFlags >= 0 && (flFlags & O_NONBLOCK) != 0, true,
	          "O_NONBLOCK set");

	int fdFlags = ::fcntl(fd, F_GETFD, 0);
	checkBool(fdFlags >= 0 && (fdFlags & FD_CLOEXEC) != 0, true,
	          "FD_CLOEXEC set");

	ServerConfig vhost;
	listener.addVirtualHost(&vhost);
	listener.addVirtualHost(NULL);
	checkBool(listener.getVirtualHosts().size() == 1 &&
	              listener.getVirtualHosts()[0] == &vhost,
	          true, "virtual host registration");

	bool threw = false;
	try {
		ListenSocket conflict(server, "127.0.0.1", existingPort);
	} catch (const std::runtime_error&) {
		threw = true;
	}
	checkBool(threw, true, "duplicate bind throws");
	endCase();
}

static void testConnectionKeepAliveAndDynamicEpollout(Server& server) {
	beginCase("keep_alive_epollout");
	int sv[2];
	makeSocketPair(sv);

	Connection* conn = new Connection(server, sv[0], "127.0.0.1", 12345, NULL);
	checkInt(conn->getFd(), sv[0], "fd matches");
	checkStr(conn->getIp(), "127.0.0.1", "ip matches");
	checkInt(conn->getPort(), 12345, "port matches");
	checkBool(conn->getListenSocket() == NULL, true, "listener ptr");
	checkBool(conn->getDesiredEvents() == EPOLLIN, true, "initial EPOLLIN");

	server.registerHandler(conn);

	conn->queueResponse("chunk", false);
	checkBool(conn->getDesiredEvents() == (EPOLLIN | EPOLLOUT), true,
	          "EPOLLOUT enabled on queue");

	checkBool(conn->handleEvent(EPOLLOUT), true, "handleEvent keeps open");
	checkBool(conn->getDesiredEvents() == EPOLLIN, true,
	          "EPOLLOUT cleared after drain");
	checkStr(readAvailable(sv[1]), "chunk", "payload sent");

	server.scheduleClose(sv[0]);
	::close(sv[1]);
	endCase();
}

static void testConnectionPartialReadAndCloseAfter(Server& server) {
	beginCase("partial_read_close_after");
	int sv[2];
	makeSocketPair(sv);

	Connection* conn = new Connection(server, sv[0], "127.0.0.1", 23456, NULL);
	server.registerHandler(conn);

	const char* part1 = "GET / HTTP/1.1\r\n";
	checkInt(static_cast<int>(::send(sv[1], part1, std::strlen(part1), 0)),
	         static_cast<int>(std::strlen(part1)), "send part 1");
	checkBool(conn->handleEvent(EPOLLIN), true, "keeps reading after part 1");
	checkBool(conn->getDesiredEvents() == EPOLLIN, true, "still EPOLLIN only");

	const char* part2 = "Host: localhost\r\n\r\n";
	checkInt(static_cast<int>(::send(sv[1], part2, std::strlen(part2), 0)),
	         static_cast<int>(std::strlen(part2)), "send part 2");
	checkBool(conn->handleEvent(EPOLLIN), true, "queues response on part 2");
	checkBool(conn->getDesiredEvents() == EPOLLOUT, true,
	          "switches to EPOLLOUT only");

	checkBool(conn->handleEvent(EPOLLOUT), false, "closes after write");
	const std::string response = readAvailable(sv[1]);
	checkContains(response, "HTTP/1.1 200 OK\r\n", "200 OK status line");
	checkContains(response, "Hello, webserv!\n", "response body");

	server.scheduleClose(sv[0]);
	::close(sv[1]);
	endCase();
}

static void testConnectionErrorsHalfCloseAndTimeout(Server& server) {
	beginCase("errors_half_close_timeout");
	{
		int sv[2];
		makeSocketPair(sv);
		Connection* conn =
		    new Connection(server, sv[0], "127.0.0.1", 34567, NULL);
		server.registerHandler(conn);

		std::time_t now = std::time(NULL);
		checkBool(conn->isTimedOut(now + 59, 60), false,
		          "not timed out at 59s");
		checkBool(conn->isTimedOut(now + 60, 60), true, "timed out at 60s");
		checkBool(conn->handleEvent(EPOLLERR), false, "EPOLLERR closes");

		server.scheduleClose(sv[0]);
		::close(sv[1]);
	}

	{
		int sv[2];
		makeSocketPair(sv);
		Connection* conn =
		    new Connection(server, sv[0], "127.0.0.1", 34568, NULL);
		server.registerHandler(conn);

		::close(sv[1]);
		checkBool(conn->handleEvent(EPOLLIN), false, "peer EOF closes");

		server.scheduleClose(sv[0]);
	}

	{
		int sv[2];
		makeSocketPair(sv);
		Connection* conn =
		    new Connection(server, sv[0], "127.0.0.1", 34569, NULL);
		server.registerHandler(conn);

		const char* req = "GET / HTTP/1.1\r\nHost: localhost\r\n\r\n";
		checkInt(static_cast<int>(::send(sv[1], req, std::strlen(req), 0)),
		         static_cast<int>(std::strlen(req)), "send before half-close");
		checkInt(::shutdown(sv[1], SHUT_WR), 0, "peer shutdown SHUT_WR");

		checkBool(conn->handleEvent(EPOLLIN | EPOLLHUP), false,
		          "EPOLLIN|EPOLLHUP reads then signals close");
		checkBool(conn->getDesiredEvents() == EPOLLOUT, true,
		          "response queued before close");
		checkBool(conn->handleEvent(EPOLLOUT), false,
		          "flushes queued response");
		checkContains(readAvailable(sv[1]), "HTTP/1.1 200 OK\r\n",
		              "half-close response received");

		server.scheduleClose(sv[0]);
		::close(sv[1]);
	}
	endCase();
}

namespace {
class ThrowingHandler : public IEventHandler {
public:
	ThrowingHandler(int fd, bool* destroyed) : _fd(fd), _destroyed(destroyed) {}
	virtual ~ThrowingHandler() {
		if (_fd >= 0) {
			::close(_fd);
			_fd = -1;
		}
		if (_destroyed != NULL) *_destroyed = true;
	}
	virtual int getFd() const {
		return _fd;
	}
	virtual uint32_t getDesiredEvents() const {
		return EPOLLIN;
	}
	virtual bool handleEvent(uint32_t) {
		throw std::runtime_error("simulated handler failure");
	}
	virtual bool isTimedOut(std::time_t, std::time_t) const {
		return false;
	}
	virtual void onTimeout() {}

private:
	int _fd;
	bool* _destroyed;
};
} // namespace

static void testServerHandlerExceptionIsolation(Server& server, int port) {
	beginCase("handler_exception_catch");
	int sv[2];
	makeSocketPair(sv);
	bool destroyed = false;
	server.registerHandler(new ThrowingHandler(sv[0], &destroyed));

	const char* ping = "x";
	checkInt(static_cast<int>(::send(sv[1], ping, 1, 0)), 1,
	         "trigger throwing handler");
	bool escaped = false;
	try {
		server.pollOnce(50);
	} catch (...) {
		escaped = true;
	}
	checkBool(escaped, false, "pollOnce catches handler exception");
	checkBool(destroyed, true, "failing non-listener handler closed");
	::close(sv[1]);

	int clientFd = ::socket(AF_INET, SOCK_STREAM, 0);
	struct sockaddr_in addr;
	std::memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	addr.sin_port = htons(static_cast<uint16_t>(port));
	checkInt(::connect(clientFd, reinterpret_cast<struct sockaddr*>(&addr),
	                   sizeof(addr)),
	         0, "listener stays alive after client error");
	::close(clientFd);
	endCase();
}

int main(int argc, char** argv) {
	if (!TestHarness::parseArgs(argc, argv)) return 2;

	Logger::setLogLevel(Logger::ERROR);
	TestHarness::beginSuite("webserv connection", 26, 26);

	int port = findFreePort();
	std::string cfgPath = writeTempConfig(port);
	try {
		const Config config = Config::load(cfgPath);
		Server server(config);

		testListenSocketOptionsAndConflict(server, port);
		testConnectionKeepAliveAndDynamicEpollout(server);
		testConnectionPartialReadAndCloseAfter(server);
		testConnectionErrorsHalfCloseAndTimeout(server);
		testServerHandlerExceptionIsolation(server, port);

		server.shutdown();
	} catch (const std::exception& e) {
		std::remove(cfgPath.c_str());
		std::cerr << "Test harness error: " << e.what() << "\n";
		return 1;
	}
	std::remove(cfgPath.c_str());
	return TestHarness::finishSuite();
}
