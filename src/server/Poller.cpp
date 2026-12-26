#include "server/Poller.hpp"
#include "utils/Logger.hpp"
#include "utils/Utils.hpp"
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <stdexcept>
#include <string>
#include <unistd.h>

Poller& Poller::getInstance() {
	static Poller instance;
	return instance;
}

Poller::Poller() : _epollFd(-1) {
	open();
}

Poller::~Poller() {
	close();
}

void Poller::open() {
	if (_epollFd >= 0) {
		return;
	}
	_epollFd = ::epoll_create(1);
	if (_epollFd < 0) {
		throw std::runtime_error("Poller: epoll_create failed: " +
		                         std::string(std::strerror(errno)));
	}
	if (::fcntl(_epollFd, F_SETFD, FD_CLOEXEC) < 0) {
		const std::string err = std::strerror(errno);
		::close(_epollFd);
		_epollFd = -1;
		throw std::runtime_error("Poller: fcntl(FD_CLOEXEC) failed: " + err);
	}
}

void Poller::add(int fd, uint32_t events) {
	if (_epollFd < 0) {
		throw std::runtime_error("Poller::add: epoll instance is closed");
	}
	if (fd < 0) {
		throw std::runtime_error("Poller::add: invalid file descriptor");
	}
	struct epoll_event ev;
	std::memset(&ev, 0, sizeof(ev));
	ev.events = events;
	ev.data.fd = fd;
	if (::epoll_ctl(_epollFd, EPOLL_CTL_ADD, fd, &ev) < 0) {
		throw std::runtime_error("Poller::add failed for fd " +
		                         Utils::toString(fd) + ": " +
		                         std::string(std::strerror(errno)));
	}
}

void Poller::modify(int fd, uint32_t events) {
	if (_epollFd < 0) {
		throw std::runtime_error("Poller::modify: epoll instance is closed");
	}
	if (fd < 0) {
		throw std::runtime_error("Poller::modify: invalid file descriptor");
	}
	struct epoll_event ev;
	std::memset(&ev, 0, sizeof(ev));
	ev.events = events;
	ev.data.fd = fd;
	if (::epoll_ctl(_epollFd, EPOLL_CTL_MOD, fd, &ev) < 0) {
		throw std::runtime_error("Poller::modify failed for fd " +
		                         Utils::toString(fd) + ": " +
		                         std::string(std::strerror(errno)));
	}
}

void Poller::remove(int fd) {
	if (_epollFd < 0 || fd < 0) {
		return;
	}
	if (::epoll_ctl(_epollFd, EPOLL_CTL_DEL, fd, NULL) < 0) {
		Logger::warning("Poller::remove failed for fd " + Utils::toString(fd) +
		                ": " + std::string(std::strerror(errno)));
	}
}

int Poller::wait(std::vector<struct epoll_event>& outEvents, int timeoutMs) {
	if (_epollFd < 0) {
		throw std::runtime_error("Poller::wait: epoll instance is closed");
	}
	if (outEvents.empty()) {
		outEvents.resize(DEFAULT_MAX_EVENTS);
	}
	return ::epoll_wait(_epollFd, &outEvents[0],
	                    static_cast<int>(outEvents.size()), timeoutMs);
}

void Poller::close() {
	if (_epollFd >= 0) {
		::close(_epollFd);
		_epollFd = -1;
	}
}

int Poller::getFd() const {
	return _epollFd;
}

bool Poller::isOpen() const {
	return _epollFd >= 0;
}
