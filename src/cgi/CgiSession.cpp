#include "cgi/CgiSession.hpp"
#include "http/Router.hpp"
#include "server/Server.hpp"
#include "utils/Logger.hpp"
#include "utils/Utils.hpp"
#include <sys/epoll.h>

CgiSession::PipeHandler::PipeHandler(CgiSession& session, int fd, bool isStdin)
    : _session(session), _fd(fd), _isStdin(isStdin) {}

CgiSession::PipeHandler::~PipeHandler() {}

int CgiSession::PipeHandler::getFd() const {
	return _fd;
}

uint32_t CgiSession::PipeHandler::getDesiredEvents() const {
	return _isStdin ? EPOLLOUT : EPOLLIN;
}

bool CgiSession::PipeHandler::handleEvent(uint32_t events) {
	if (_isStdin) {
		if (events & (EPOLLERR | EPOLLHUP)) {
			_session.onStdinDone();
			return true;
		}
		if (events & EPOLLOUT) {
			_session.onStdinWritable();
		}
		return true;
	}
	if (events & EPOLLIN) {
		_session.onStdoutReadable();
	} else if (events & (EPOLLERR | EPOLLHUP)) {
		_session.finish(false);
	}
	return true;
}

bool CgiSession::PipeHandler::isTimedOut(std::time_t now,
                                         std::time_t timeoutSec) const {
	(void)timeoutSec;
	return !_isStdin && _session.hasTimedOut(now);
}

void CgiSession::PipeHandler::onTimeout() {
	if (!_isStdin) {
		_session.onTimeout();
	}
}

CgiSession::CgiSession(Server& server, const ServerConfig& serverConfig,
                       ICgiListener* listener, int timeoutSec)
    : _server(server)
    , _serverConfig(serverConfig)
    , _listener(listener)
    , _cgi()
    , _timeoutSec(timeoutSec)
    , _registeredStdinFd(-1)
    , _registeredStdoutFd(-1)
    , _completed(false) {}

CgiSession::~CgiSession() {
	cancel();
}

void CgiSession::start(const std::string& interpreter,
                       const CgiHandler::Request& request) {
	detachPipes();
	_cgi.terminate();
	_completed = false;
	_cgi.start(interpreter, request);
	Logger::debug(
	    "CGI started (pid=" + Utils::toString(static_cast<int>(_cgi.getPid())) +
	    ", script=" + request.scriptFilename + ")");

	const int stdinFd = _cgi.getStdinFd();
	const int stdoutFd = _cgi.getStdoutFd();
	try {
		if (stdinFd >= 0) {
			PipeHandler* inHandler = new PipeHandler(*this, stdinFd, true);
			try {
				_server.registerHandler(inHandler);
				_registeredStdinFd = stdinFd;
			} catch (...) {
				delete inHandler;
				throw;
			}
		}
		if (stdoutFd >= 0) {
			PipeHandler* outHandler = new PipeHandler(*this, stdoutFd, false);
			try {
				_server.registerHandler(outHandler);
				_registeredStdoutFd = stdoutFd;
			} catch (...) {
				delete outHandler;
				throw;
			}
		}
	} catch (...) {
		detachPipes();
		_cgi.terminate();
		_completed = true;
		throw;
	}
}

void CgiSession::cancel() {
	const pid_t pid = _cgi.getPid();
	_listener = NULL;
	_completed = true;
	detachPipes();
	_cgi.terminate();
	if (pid > 0) {
		Logger::debug("CGI cancelled (pid=" +
		              Utils::toString(static_cast<int>(pid)) + ")");
	}
}

bool CgiSession::isCompleted() const {
	return _completed;
}

pid_t CgiSession::getPid() const {
	return _cgi.getPid();
}

int CgiSession::getStdinFd() const {
	return _cgi.getStdinFd();
}

int CgiSession::getStdoutFd() const {
	return _cgi.getStdoutFd();
}

void CgiSession::onStdinWritable() {
	if (_completed) return;
	if (!_cgi.stepWrite()) {
		onStdinDone();
	}
}

void CgiSession::onStdinDone() {
	if (_registeredStdinFd >= 0) {
		const int fd = _registeredStdinFd;
		_registeredStdinFd = -1;
		_server.detachHandler(fd);
	}
	_cgi.closeStdin();
}

void CgiSession::onStdoutReadable() {
	if (_completed) return;
	if (!_cgi.stepRead()) {
		finish(false);
	}
}

void CgiSession::onTimeout() {
	finish(true);
}

bool CgiSession::hasTimedOut(std::time_t now) const {
	return !_completed && _cgi.hasTimedOut(now, _timeoutSec);
}

void CgiSession::detachPipes() {
	if (_registeredStdinFd >= 0) {
		const int fd = _registeredStdinFd;
		_registeredStdinFd = -1;
		_server.detachHandler(fd);
	}
	if (_registeredStdoutFd >= 0) {
		const int fd = _registeredStdoutFd;
		_registeredStdoutFd = -1;
		_server.detachHandler(fd);
	}
}

void CgiSession::finish(bool timedOut) {
	if (_completed) return;
	_completed = true;
	detachPipes();

	HttpResponse response;
	if (timedOut) {
		const pid_t pid = _cgi.getPid();
		_cgi.terminate();
		Logger::debug("CGI timed out (pid=" +
		              Utils::toString(static_cast<int>(pid)) + ") -> 504");
		response = Router::error(504, _serverConfig);
	} else {
		_cgi.finishRead();
		response =
		    CgiHandler::toHttpResponse(_cgi.buildResponse(), _serverConfig);
		Logger::debug("CGI finished -> " + Utils::toString(response.status));
	}

	ICgiListener* listener = _listener;
	_listener = NULL;
	if (listener != NULL) {
		listener->onCgiComplete(response);
	}
}
