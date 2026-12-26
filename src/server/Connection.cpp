#include "server/Connection.hpp"
#include "server/IRequestHandler.hpp"
#include "server/Server.hpp"
#include "utils/Logger.hpp"
#include "utils/Utils.hpp"
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>

Connection::Connection(Server& server, int fd, const std::string& ip, int port,
                       const ListenSocket* listener)
    : _fd(fd)
    , _ip(ip)
    , _port(port)
    , _server(server)
    , _listenSocket(listener)
    , _readBuffer()
    , _writeBuffer()
    , _writeOffset(0)
    , _state(READING)
    , _lastActivity(std::time(NULL))
    , _requestHandler(NULL) {
	Logger::debug("Accepted connection from " + _ip + ":" +
	              Utils::toString(_port) + " (fd=" + Utils::toString(_fd) +
	              ")");
}

Connection::~Connection() {
	delete _requestHandler;
	_requestHandler = NULL;
	if (_fd >= 0) {
		Logger::debug("Closed connection " + _ip + ":" +
		              Utils::toString(_port) + " (fd=" + Utils::toString(_fd) +
		              ")");
		::close(_fd);
		_fd = -1;
	}
}

int Connection::getFd() const {
	return _fd;
}

uint32_t Connection::getDesiredEvents() const {
	uint32_t events = 0;
	if (_state != CLOSING) {
		events = EPOLLIN;
	}
	if (_writeOffset < _writeBuffer.size()) {
		events |= EPOLLOUT;
	}
	return events;
}

bool Connection::handleEvent(uint32_t events) {
	if (events & EPOLLERR) {
		Logger::debug("Connection EPOLLERR on fd=" + Utils::toString(_fd));
		return false;
	}
	if ((events & EPOLLIN) && _state != CLOSING) {
		if (!handleRead()) {
			return false;
		}
	}
	if ((events & EPOLLOUT) && _writeOffset < _writeBuffer.size()) {
		if (!handleWrite()) {
			return false;
		}
	}
	if (events & EPOLLHUP) {
		Logger::debug("Connection EPOLLHUP on fd=" + Utils::toString(_fd));
		return false;
	}
	if (_state == CLOSING && _writeOffset >= _writeBuffer.size()) {
		return false;
	}
	return true;
}

bool Connection::isTimedOut(std::time_t now, std::time_t timeoutSec) const {
	return (now - _lastActivity) >= timeoutSec;
}

void Connection::onTimeout() {}

void Connection::queueResponse(const std::string& data, bool closeAfter) {
	_writeBuffer.append(data);
	_state = closeAfter ? CLOSING : WRITING;
	_server.syncEvents(_fd);
}

void Connection::touch() {
	_lastActivity = std::time(NULL);
}

const std::string& Connection::getIp() const {
	return _ip;
}

int Connection::getPort() const {
	return _port;
}

const ListenSocket* Connection::getListenSocket() const {
	return _listenSocket;
}

bool Connection::handleRead() {
	char buf[READ_BUFFER_SIZE];
	ssize_t bytesRead = ::recv(_fd, buf, sizeof(buf), 0);
	if (bytesRead <= 0) {
		return false;
	}
	touch();
	_readBuffer.append(buf, static_cast<std::size_t>(bytesRead));
	processRequest();
	return true;
}

bool Connection::handleWrite() {
	const std::size_t remaining = _writeBuffer.size() - _writeOffset;
	ssize_t bytesSent =
	    ::send(_fd, _writeBuffer.data() + _writeOffset, remaining, 0);
	if (bytesSent <= 0) {
		return false;
	}
	touch();
	_writeOffset += static_cast<std::size_t>(bytesSent);
	if (_writeOffset >= _writeBuffer.size()) {
		_writeBuffer.clear();
		_writeOffset = 0;
		if (_requestHandler != NULL) {
			_requestHandler->onWriteReady(*this);
		}
		if (_state == CLOSING && _writeBuffer.empty()) {
			return false;
		}
		if (_state == WRITING && _writeBuffer.empty()) {
			_state = READING;
		}
	}
	return true;
}

void Connection::processRequest() {
	if (_readBuffer.find("\r\n\r\n") != std::string::npos) {
		_readBuffer.clear();
		const std::string response = "HTTP/1.1 200 OK\r\n"
		                             "Content-Type: text/plain\r\n"
		                             "Content-Length: 16\r\n"
		                             "Connection: close\r\n"
		                             "\r\n"
		                             "Hello, webserv!\n";
		queueResponse(response, true);
	}
}
