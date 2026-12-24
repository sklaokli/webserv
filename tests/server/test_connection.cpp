#include "config/Config.hpp"
#include "config/ServerConfig.hpp"
#include "server/Connection.hpp"
#include "server/ListenSocket.hpp"
#include "server/Server.hpp"
#include "utils/Utils.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <netinet/in.h>
#include <stdexcept>
#include <string>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>

static int findFreePort() {
	int fd = ::socket(AF_INET, SOCK_STREAM, 0);
	assert(fd >= 0);

	struct sockaddr_in addr;
	std::memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	addr.sin_port = 0;

	assert(::bind(fd, reinterpret_cast<struct sockaddr*>(&addr),
	              sizeof(addr)) == 0);
	socklen_t len = sizeof(addr);
	assert(::getsockname(fd, reinterpret_cast<struct sockaddr*>(&addr), &len) ==
	       0);
	int port = static_cast<int>(ntohs(addr.sin_port));
	::close(fd);
	return port;
}

static std::string writeTempConfig(int port) {
	const std::string path =
	    "/tmp/webserv_test_connection_" + Utils::toString(::getpid()) + ".conf";
	std::ofstream out(path.c_str());
	assert(out.is_open());
	out << "server {\n"
	    << "    listen " << port << ";\n"
	    << "    host 127.0.0.1;\n"
	    << "    root ./www;\n"
	    << "    location / {\n"
	    << "        allow_methods GET;\n"
	    << "    }\n"
	    << "}\n";
	out.close();
	return path;
}

static void makeSocketPair(int sv[2]) {
	assert(::socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
	for (int i = 0; i < 2; ++i) {
		int flags = ::fcntl(sv[i], F_GETFL, 0);
		assert(flags >= 0);
		assert(::fcntl(sv[i], F_SETFL, flags | O_NONBLOCK) == 0);
		int fdFlags = ::fcntl(sv[i], F_GETFD, 0);
		assert(fdFlags >= 0);
		assert(::fcntl(sv[i], F_SETFD, fdFlags | FD_CLOEXEC) == 0);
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
	int port = findFreePort();
	ListenSocket listener(server, "127.0.0.1", port);

	int fd = listener.getFd();
	assert(fd >= 0);
	assert(listener.getEndpoint() == "127.0.0.1:" + Utils::toString(port));
	assert(listener.getDesiredEvents() == EPOLLIN);
	assert(!listener.isTimedOut(std::time(NULL) + 1000, 60));

	int reuse = 0;
	socklen_t reuseLen = sizeof(reuse);
	assert(::getsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, &reuseLen) == 0);
	assert(reuse != 0);

	int flFlags = ::fcntl(fd, F_GETFL, 0);
	assert(flFlags >= 0);
	assert((flFlags & O_NONBLOCK) != 0);

	int fdFlags = ::fcntl(fd, F_GETFD, 0);
	assert(fdFlags >= 0);
	assert((fdFlags & FD_CLOEXEC) != 0);

	ServerConfig vhost;
	listener.addVirtualHost(&vhost);
	assert(listener.getVirtualHosts().size() == 1);
	assert(listener.getVirtualHosts()[0] == &vhost);

	listener.addVirtualHost(NULL);
	assert(listener.getVirtualHosts().size() == 1);

	bool threw = false;
	try {
		ListenSocket conflict(server, "127.0.0.1", existingPort);
	} catch (const std::runtime_error&) {
		threw = true;
	}
	assert(threw);
}

static void testConnectionKeepAliveAndDynamicEpollout(Server& server) {
	int sv[2];
	makeSocketPair(sv);

	Connection* conn = new Connection(server, sv[0], "127.0.0.1", 12345, NULL);
	assert(conn->getFd() == sv[0]);
	assert(conn->getIp() == "127.0.0.1");
	assert(conn->getPort() == 12345);
	assert(conn->getListenSocket() == NULL);
	assert(conn->getDesiredEvents() == EPOLLIN);

	server.registerHandler(conn);

	conn->queueResponse("chunk", false);
	assert(conn->getDesiredEvents() == (EPOLLIN | EPOLLOUT));

	assert(conn->handleEvent(EPOLLOUT));
	assert(conn->getDesiredEvents() == EPOLLIN);
	assert(readAvailable(sv[1]) == "chunk");

	server.scheduleClose(sv[0]);
	::close(sv[1]);
}

static void testConnectionPartialReadAndCloseAfter(Server& server) {
	int sv[2];
	makeSocketPair(sv);

	Connection* conn = new Connection(server, sv[0], "127.0.0.1", 23456, NULL);
	server.registerHandler(conn);

	const char* part1 = "GET / HTTP/1.1\r\n";
	assert(::send(sv[1], part1, std::strlen(part1), 0) ==
	       static_cast<ssize_t>(std::strlen(part1)));
	assert(conn->handleEvent(EPOLLIN));
	assert(conn->getDesiredEvents() == EPOLLIN);

	const char* part2 = "Host: localhost\r\n\r\n";
	assert(::send(sv[1], part2, std::strlen(part2), 0) ==
	       static_cast<ssize_t>(std::strlen(part2)));
	assert(conn->handleEvent(EPOLLIN));
	assert(conn->getDesiredEvents() == EPOLLOUT);

	assert(!conn->handleEvent(EPOLLOUT));
	const std::string response = readAvailable(sv[1]);
	assert(response.find("HTTP/1.1 200 OK\r\n") == 0);
	assert(response.find("Hello, webserv!\n") != std::string::npos);

	server.scheduleClose(sv[0]);
	::close(sv[1]);
}

static void testConnectionErrorsHalfCloseAndTimeout(Server& server) {
	// Timeout boundary check
	{
		int sv[2];
		makeSocketPair(sv);
		Connection* conn =
		    new Connection(server, sv[0], "127.0.0.1", 34567, NULL);
		server.registerHandler(conn);

		std::time_t now = std::time(NULL);
		assert(!conn->isTimedOut(now + 59, 60));
		assert(conn->isTimedOut(now + 60, 60));

		// EPOLLERR closes immediately
		assert(!conn->handleEvent(EPOLLERR));

		server.scheduleClose(sv[0]);
		::close(sv[1]);
	}

	// Peer EOF (recv == 0) closes cleanly
	{
		int sv[2];
		makeSocketPair(sv);
		Connection* conn =
		    new Connection(server, sv[0], "127.0.0.1", 34568, NULL);
		server.registerHandler(conn);

		::close(sv[1]);
		assert(!conn->handleEvent(EPOLLIN));

		server.scheduleClose(sv[0]);
	}

	// Half-close (EPOLLIN | EPOLLHUP) still reads and queues response
	{
		int sv[2];
		makeSocketPair(sv);
		Connection* conn =
		    new Connection(server, sv[0], "127.0.0.1", 34569, NULL);
		server.registerHandler(conn);

		const char* req = "GET / HTTP/1.1\r\nHost: localhost\r\n\r\n";
		assert(::send(sv[1], req, std::strlen(req), 0) ==
		       static_cast<ssize_t>(std::strlen(req)));
		assert(::shutdown(sv[1], SHUT_WR) == 0);

		assert(!conn->handleEvent(EPOLLIN | EPOLLHUP));
		assert(conn->getDesiredEvents() == EPOLLOUT);
		assert(!conn->handleEvent(EPOLLOUT));
		const std::string response = readAvailable(sv[1]);
		assert(response.find("HTTP/1.1 200 OK\r\n") == 0);

		server.scheduleClose(sv[0]);
		::close(sv[1]);
	}
}

int main() {
	int port = findFreePort();
	std::string cfgPath = writeTempConfig(port);

	const Config config = Config::load(cfgPath);
	Server server(config);

	testListenSocketOptionsAndConflict(server, port);
	testConnectionKeepAliveAndDynamicEpollout(server);
	testConnectionPartialReadAndCloseAfter(server);
	testConnectionErrorsHalfCloseAndTimeout(server);

	server.shutdown();
	std::remove(cfgPath.c_str());

	std::cout << "[test_connection] All tests passed." << std::endl;
	return 0;
}
