#include "server/ListenSocket.hpp"
#include "server/Server.hpp"
#include "utils/Logger.hpp"
#include "utils/Utils.hpp"
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdexcept>
#include <sys/socket.h>
#include <unistd.h>

static bool setNonBlockCloexec(int fd) {
	if (::fcntl(fd, F_SETFL, O_NONBLOCK) < 0) {
		return false;
	}
	if (::fcntl(fd, F_SETFD, FD_CLOEXEC) < 0) {
		return false;
	}
	return true;
}

ListenSocket::ListenSocket(Server& server, const std::string& host, int port)
    : _fd(-1)
    , _host(host)
    , _port(port)
    , _endpoint(host + ":" + Utils::toString(port))
    , _server(server)
    , _vhosts() {
	struct addrinfo hints;
	std::memset(&hints, 0, sizeof(hints));
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	hints.ai_flags = AI_PASSIVE;

	struct addrinfo* res = NULL;
	const std::string portStr = Utils::toString(_port);
	const char* node = _host.empty() ? NULL : _host.c_str();
	int status = ::getaddrinfo(node, portStr.c_str(), &hints, &res);
	if (status != 0) {
		throw std::runtime_error("ListenSocket: getaddrinfo failed for " +
		                         _endpoint + ": " +
		                         std::string(::gai_strerror(status)));
	}

	_fd = ::socket(res->ai_family, res->ai_socktype, res->ai_protocol);
	if (_fd < 0) {
		const std::string err = std::strerror(errno);
		::freeaddrinfo(res);
		throw std::runtime_error("ListenSocket: socket failed for " +
		                         _endpoint + ": " + err);
	}

	int opt = 1;
	if (::setsockopt(_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
		const std::string err = std::strerror(errno);
		::close(_fd);
		_fd = -1;
		::freeaddrinfo(res);
		throw std::runtime_error(
		    "ListenSocket: setsockopt(SO_REUSEADDR) failed for " + _endpoint +
		    ": " + err);
	}

	if (!setNonBlockCloexec(_fd)) {
		const std::string err = std::strerror(errno);
		::close(_fd);
		_fd = -1;
		::freeaddrinfo(res);
		throw std::runtime_error("ListenSocket: fcntl failed for " + _endpoint +
		                         ": " + err);
	}

	if (::bind(_fd, res->ai_addr, res->ai_addrlen) < 0) {
		const std::string err = std::strerror(errno);
		::close(_fd);
		_fd = -1;
		::freeaddrinfo(res);
		throw std::runtime_error("ListenSocket: bind failed for " + _endpoint +
		                         ": " + err);
	}

	::freeaddrinfo(res);

	if (::listen(_fd, SOMAXCONN) < 0) {
		const std::string err = std::strerror(errno);
		::close(_fd);
		_fd = -1;
		throw std::runtime_error("ListenSocket: listen failed for " +
		                         _endpoint + ": " + err);
	}

	Logger::info("Listening on " + _endpoint + " (fd=" + Utils::toString(_fd) +
	             ")");
}

ListenSocket::~ListenSocket() {
	if (_fd >= 0) {
		::close(_fd);
		_fd = -1;
	}
}

void ListenSocket::addVirtualHost(const ServerConfig* cfg) {
	if (cfg != NULL) {
		_vhosts.push_back(cfg);
	}
}

int ListenSocket::getFd() const {
	return _fd;
}

const std::string& ListenSocket::getEndpoint() const {
	return _endpoint;
}

const std::vector<const ServerConfig*>& ListenSocket::getVirtualHosts() const {
	return _vhosts;
}

uint32_t ListenSocket::getDesiredEvents() const {
	return EPOLLIN;
}

bool ListenSocket::handleEvent(uint32_t events) {
	if (events & EPOLLERR) {
		Logger::error("ListenSocket: EPOLLERR on " + _endpoint);
		return true;
	}
	if (events & EPOLLIN) {
		std::string clientIp;
		int clientPort = 0;
		int clientFd = acceptConnection(clientIp, clientPort);
		if (clientFd >= 0) {
			_server.onAccept(clientFd, clientIp, clientPort, this);
		} else {
			Logger::warning("ListenSocket: accept failed on " + _endpoint);
		}
	}
	return true;
}

bool ListenSocket::isTimedOut(std::time_t now, std::time_t timeoutSec) const {
	(void)now;
	(void)timeoutSec;
	return false;
}

void ListenSocket::onTimeout() {}

int ListenSocket::acceptConnection(std::string& outIp, int& outPort) const {
	struct sockaddr_in addr;
	socklen_t addrLen = sizeof(addr);
	std::memset(&addr, 0, sizeof(addr));

	int clientFd =
	    ::accept(_fd, reinterpret_cast<struct sockaddr*>(&addr), &addrLen);
	if (clientFd < 0) {
		return -1;
	}
	if (!setNonBlockCloexec(clientFd)) {
		::close(clientFd);
		return -1;
	}
	const uint32_t ip = ntohl(addr.sin_addr.s_addr);
	outIp = Utils::toString((ip >> 24) & 0xFF) + "." +
	        Utils::toString((ip >> 16) & 0xFF) + "." +
	        Utils::toString((ip >> 8) & 0xFF) + "." +
	        Utils::toString(ip & 0xFF);
	outPort = static_cast<int>(ntohs(addr.sin_port));
	return clientFd;
}
