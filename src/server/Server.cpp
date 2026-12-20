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
#include <cstring>
#include <exception>
#include <stdexcept>
#include <unistd.h>

static volatile sig_atomic_t g_running = 1;

static void handleSignal(int) {
	g_running = 0;
}

Server::Server(const Config& config)
    : _config(config)
    , _handlers()
    , _registeredEvents()
    , _pendingClose()
    , _lastTimeoutCheck(std::time(NULL)) {
	initSignals();
	try {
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
	g_running = 1;
	::signal(SIGPIPE, SIG_IGN);

	struct sigaction sa;
	std::memset(&sa, 0, sizeof(sa));
	sa.sa_handler = handleSignal;
	sigemptyset(&sa.sa_mask);
	sa.sa_flags = 0;

	if (::sigaction(SIGINT, &sa, NULL) < 0) {
		throw std::runtime_error("Server: failed to install SIGINT handler");
	}
	if (::sigaction(SIGTERM, &sa, NULL) < 0) {
		throw std::runtime_error("Server: failed to install SIGTERM handler");
	}
}

void Server::initSockets() {
	const std::vector<ServerConfig>& servers = _config.getServers();
	std::map<std::string, ListenSocket*> listenersByEndpoint;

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
			listenersByEndpoint[endpoint] = listener;
		} else {
			it->second->addVirtualHost(&cfg);
		}
	}
}

void Server::run() {
	Poller& poller = Poller::getInstance();
	std::vector<struct epoll_event> events(MAX_EVENTS);

	Logger::info("Server event loop started");
	while (g_running) {
		int ready = poller.wait(events, EPOLL_TIMEOUT_MS);
		if (!g_running) {
			break;
		}
		if (ready > 0) {
			for (int i = 0; i < ready; ++i) {
				int fd = events[i].data.fd;
				std::map<int, IEventHandler*>::iterator it = _handlers.find(fd);
				if (it == _handlers.end()) {
					continue;
				}
				const bool keepOpen = it->second->handleEvent(events[i].events);
				if (!keepOpen) {
					scheduleClose(fd);
				} else {
					syncEvents(fd);
				}
				flushPendingCloses();
			}
		}
		checkTimeouts();
	}
	shutdown();
}

void Server::shutdown() {
	_pendingClose.clear();
	Poller& poller = Poller::getInstance();

	for (std::map<int, IEventHandler*>::reverse_iterator it =
	         _handlers.rbegin();
	     it != _handlers.rend(); ++it) {
		poller.remove(it->first);
		delete it->second;
	}
	_handlers.clear();
	_registeredEvents.clear();
	poller.close();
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

void Server::onAccept(int fd, const std::string& ip, int port,
                      const ListenSocket* listener) {
	IEventHandler* handler = NULL;
	try {
		handler = createConnection(fd, ip, port, listener);
	} catch (const std::exception& e) {
		Logger::error("Server::onAccept: createConnection failed: " +
		              std::string(e.what()));
		::close(fd);
		return;
	}
	try {
		registerHandler(handler);
	} catch (const std::exception& e) {
		Logger::error("Server::onAccept: registerHandler failed: " +
		              std::string(e.what()));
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
	while (!_pendingClose.empty()) {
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
			_handlers.erase(it);
			delete handler;
		}
	}
}

void Server::checkTimeouts() {
	const std::time_t now = std::time(NULL);
	if (now == _lastTimeoutCheck) {
		return;
	}
	_lastTimeoutCheck = now;

	for (std::map<int, IEventHandler*>::const_iterator it = _handlers.begin();
	     it != _handlers.end(); ++it) {
		if (it->second->isTimedOut(now, CLIENT_TIMEOUT_SEC)) {
			Logger::info("Disconnecting idle client fd=" +
			             Utils::toString(it->first));
			scheduleClose(it->first);
		}
	}
	flushPendingCloses();
}
