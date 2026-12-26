#ifndef LISTENSOCKET_HPP
#define LISTENSOCKET_HPP

#include "server/IEventHandler.hpp"
#include <ctime>
#include <string>
#include <sys/epoll.h>
#include <vector>

class Server;
class ServerConfig;

class ListenSocket : public IEventHandler {
public:
	ListenSocket(Server& server, const std::string& host, int port);
	virtual ~ListenSocket();

	void addVirtualHost(const ServerConfig* cfg);

	virtual int getFd() const;
	const std::string& getEndpoint() const;
	const std::vector<const ServerConfig*>& getVirtualHosts() const;

	virtual uint32_t getDesiredEvents() const;
	virtual bool handleEvent(uint32_t events);
	virtual bool isTimedOut(std::time_t now, std::time_t timeoutSec) const;
	virtual void onTimeout();

private:
	ListenSocket(const ListenSocket&);
	ListenSocket& operator=(const ListenSocket&);

	int acceptConnection(std::string& outIp, int& outPort) const;

	int _fd;
	std::string _host;
	int _port;
	std::string _endpoint;
	Server& _server;
	std::vector<const ServerConfig*> _vhosts;
};

#endif
