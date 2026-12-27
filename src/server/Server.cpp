#include "server/Server.hpp"
#include "config/Config.hpp"
#include "config/ServerConfig.hpp"
#include "server/Connection.hpp"
#include "server/IEventHandler.hpp"
#include "server/ListenSocket.hpp"
#include "server/Poller.hpp"
#include "utils/Logger.hpp"
#include "utils/Utils.hpp"
#include <csignal>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <sys/wait.h>
#include <unistd.h>

static volatile sig_atomic_t g_signal = 0;

static void handleSignal(int sig) {
	g_signal = sig;
}

static std::string formatVirtualHostNames(const ListenSocket& listener) {
	const std::vector<const ServerConfig*>& vhosts = listener.getVirtualHosts();
	std::string out;
	for (std::size_t i = 0; i < vhosts.size(); ++i) {
		const std::vector<std::string>& names = vhosts[i]->getServerNames();
		for (std::size_t j = 0; j < names.size(); ++j) {
			if (!out.empty()) out += ", ";
			out += names[j];
		}
	}
	return out;
}

Server::Server(const Config& config)
    : _config(config)
    , _handlers()
    , _registeredEvents()
    , _listenerFds()
    , _events(MAX_EVENTS)
    , _pendingClose()
    , _pendingDelete()
    , _lastTimeoutCheck(std::time(NULL)) {
	initSignals();
	try {
		Poller::getInstance().open();
		initSockets();
	} catch (...) {
		shutdown();
		throw;
	}
}

Server::~Server() {
	shutdown();
}

void Server::initSignals() {
	g_signal = 0;
	if (std::signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
		throw std::runtime_error("Server: failed to ignore SIGPIPE");
	}
	if (std::signal(SIGINT, handleSignal) == SIG_ERR) {
		throw std::runtime_error("Server: failed to install SIGINT handler");
	}
	if (std::signal(SIGTERM, handleSignal) == SIG_ERR) {
		throw std::runtime_error("Server: failed to install SIGTERM handler");
	}
}

void Server::initSockets() {
	const std::vector<ServerConfig>& servers = _config.getServers();
	std::map<std::string, ListenSocket*> listenersByEndpoint;
	std::vector<ListenSocket*> orderedListeners;

	for (std::size_t i = 0; i < servers.size(); ++i) {
		const ServerConfig& cfg = servers[i];
		const std::string endpoint = cfg.getEndpoint();
		std::map<std::string, ListenSocket*>::iterator it =
		    listenersByEndpoint.find(endpoint);
		if (it == listenersByEndpoint.end()) {
			ListenSocket* listener =
			    new ListenSocket(*this, cfg.getHost(), cfg.getPort());
			listener->addVirtualHost(&cfg);
			try {
				registerHandler(listener);
			} catch (...) {
				delete listener;
				throw;
			}
			_listenerFds.insert(listener->getFd());
			listenersByEndpoint[endpoint] = listener;
			orderedListeners.push_back(listener);
		} else {
			it->second->addVirtualHost(&cfg);
		}
	}

	for (std::size_t i = 0; i < orderedListeners.size(); ++i) {
		const ListenSocket& listener = *orderedListeners[i];
		const std::string names = formatVirtualHostNames(listener);
		std::string line = "Listening on http://" + listener.getEndpoint();
		if (!names.empty()) {
			line += " (" + names + ")";
		}
		line += " [fd=" + Utils::toString(listener.getFd()) + "]";
		Logger::info(line);
	}
}

void Server::run() {
	Logger::info("Ready - press Ctrl+C to stop");
	while (g_signal == 0) {
		pollOnce(EPOLL_TIMEOUT_MS);
	}
	if (g_signal == SIGINT) {
		std::cout << '\n';
		Logger::info("Received SIGINT, shutting down...");
	} else if (g_signal == SIGTERM) {
		Logger::info("Received SIGTERM, shutting down...");
	} else if (g_signal != 0) {
		Logger::info("Received signal " +
		             Utils::toString(static_cast<int>(g_signal)) +
		             ", shutting down...");
	}
	shutdown();
}

void Server::pollOnce(int timeoutMs) {
	Poller& poller = Poller::getInstance();

	int ready = poller.wait(_events, timeoutMs);
	if (g_signal != 0) {
		return;
	}
	if (ready > 0) {
		for (int i = 0; i < ready; ++i) {
			int fd = _events[i].data.fd;
			std::map<int, IEventHandler*>::iterator it = _handlers.find(fd);
			if (it == _handlers.end()) {
				continue;
			}
			try {
				const bool keepOpen =
				    it->second->handleEvent(_events[i].events);
				if (!keepOpen) {
					scheduleClose(fd);
				} else {
					syncEvents(fd);
				}
			} catch (const std::exception& e) {
				Logger::error("Server: handler error on fd=" +
				              Utils::toString(fd) + ": " + e.what());
				if (_listenerFds.find(fd) == _listenerFds.end()) {
					scheduleClose(fd);
				}
			} catch (...) {
				Logger::error("Server: unknown handler error on fd=" +
				              Utils::toString(fd));
				if (_listenerFds.find(fd) == _listenerFds.end()) {
					scheduleClose(fd);
				}
			}
			flushPendingCloses();
		}
	}
	checkTimeouts();
}

void Server::shutdown() {
	_pendingClose.clear();
	for (std::size_t i = 0; i < _pendingDelete.size(); ++i) {
		delete _pendingDelete[i];
	}
	_pendingDelete.clear();
	Poller& poller = Poller::getInstance();

	for (std::map<int, IEventHandler*>::reverse_iterator it =
	         _handlers.rbegin();
	     it != _handlers.rend(); ++it) {
		poller.remove(it->first);
		delete it->second;
	}
	_handlers.clear();
	_registeredEvents.clear();
	_listenerFds.clear();
	poller.close();
	reapZombies();
}

void Server::registerHandler(IEventHandler* handler) {
	if (handler == NULL) {
		return;
	}
	const int fd = handler->getFd();
	const uint32_t events = handler->getDesiredEvents();
	Poller::getInstance().add(fd, events);
	_handlers[fd] = handler;
	_registeredEvents[fd] = events;
}

void Server::detachHandler(int fd) {
	std::map<int, IEventHandler*>::iterator it = _handlers.find(fd);
	if (it == _handlers.end()) {
		return;
	}
	IEventHandler* handler = it->second;
	Poller::getInstance().remove(fd);
	_registeredEvents.erase(fd);
	_listenerFds.erase(fd);
	_handlers.erase(it);
	_pendingDelete.push_back(handler);
}

void Server::onAccept(int fd, const std::string& ip, int port,
                      const ListenSocket* listener) {
	if (_handlers.size() >= _listenerFds.size() + MAX_CONNECTIONS) {
		Logger::warning("Server::onAccept: max connections reached, closing "
		                "fd=" +
		                Utils::toString(fd));
		::close(fd);
		return;
	}
	IEventHandler* handler = NULL;
	try {
		handler = createConnection(fd, ip, port, listener);
	} catch (const std::exception& e) {
		Logger::error("Server::onAccept: createConnection failed: " +
		              std::string(e.what()));
		::close(fd);
		return;
	} catch (...) {
		Logger::error("Server::onAccept: createConnection failed (unknown)");
		::close(fd);
		return;
	}
	try {
		registerHandler(handler);
	} catch (const std::exception& e) {
		Logger::error("Server::onAccept: registerHandler failed: " +
		              std::string(e.what()));
		delete handler;
	} catch (...) {
		Logger::error("Server::onAccept: registerHandler failed (unknown)");
		delete handler;
	}
}

void Server::scheduleClose(int fd) {
	_pendingClose.push_back(fd);
}

void Server::syncEvents(int fd) {
	std::map<int, IEventHandler*>::iterator it = _handlers.find(fd);
	if (it == _handlers.end()) {
		return;
	}
	const uint32_t desired = it->second->getDesiredEvents();
	std::map<int, uint32_t>::iterator regIt = _registeredEvents.find(fd);
	if (regIt != _registeredEvents.end() && regIt->second == desired) {
		return;
	}
	const uint32_t prev =
	    (regIt != _registeredEvents.end()) ? regIt->second : 0;
	Poller::getInstance().modify(fd, desired);
	_registeredEvents[fd] = desired;
	if ((prev & EPOLLOUT) != (desired & EPOLLOUT)) {
		Logger::debug(
		    "EPOLLOUT " +
		    std::string((desired & EPOLLOUT) ? "enabled" : "disabled") +
		    " on fd=" + Utils::toString(fd));
	}
}

IEventHandler* Server::createConnection(int fd, const std::string& ip, int port,
                                        const ListenSocket* listener) {
	return new Connection(*this, fd, ip, port, listener);
}

void Server::flushPendingCloses() {
	Poller& poller = Poller::getInstance();
	while (!_pendingClose.empty() || !_pendingDelete.empty()) {
		std::vector<int> closing;
		closing.swap(_pendingClose);
		for (std::size_t i = 0; i < closing.size(); ++i) {
			const int fd = closing[i];
			std::map<int, IEventHandler*>::iterator it = _handlers.find(fd);
			if (it == _handlers.end()) {
				continue;
			}
			IEventHandler* handler = it->second;
			poller.remove(fd);
			_registeredEvents.erase(fd);
			_listenerFds.erase(fd);
			_handlers.erase(it);
			delete handler;
		}
		std::vector<IEventHandler*> deleting;
		deleting.swap(_pendingDelete);
		for (std::size_t i = 0; i < deleting.size(); ++i) {
			delete deleting[i];
		}
	}
}

void Server::checkTimeouts() {
	const std::time_t now = std::time(NULL);
	if (now == _lastTimeoutCheck) {
		return;
	}
	_lastTimeoutCheck = now;

	std::vector<int> timedOut;
	for (std::map<int, IEventHandler*>::const_iterator it = _handlers.begin();
	     it != _handlers.end(); ++it) {
		if (it->second->isTimedOut(now, CLIENT_TIMEOUT_SEC)) {
			timedOut.push_back(it->first);
		}
	}
	for (std::size_t i = 0; i < timedOut.size(); ++i) {
		const int fd = timedOut[i];
		std::map<int, IEventHandler*>::iterator it = _handlers.find(fd);
		if (it == _handlers.end()) {
			continue;
		}
		try {
			it->second->onTimeout();
		} catch (const std::exception& e) {
			Logger::error("Server: timeout handler error on fd=" +
			              Utils::toString(fd) + ": " + e.what());
		} catch (...) {
			Logger::error("Server: unknown timeout handler error on fd=" +
			              Utils::toString(fd));
		}
		if (_handlers.find(fd) != _handlers.end() &&
		    _listenerFds.find(fd) == _listenerFds.end()) {
			Logger::info("Disconnecting idle client fd=" + Utils::toString(fd));
			scheduleClose(fd);
		}
	}
	flushPendingCloses();
}

void Server::reapZombies() {
	int status = 0;
	while (::waitpid(-1, &status, WNOHANG) > 0) {
	}
}
