#ifndef CONNECTION_HPP
#define CONNECTION_HPP

#include "server/IEventHandler.hpp"
#include <cstddef>
#include <ctime>
#include <string>
#include <sys/epoll.h>

class IRequestHandler;
class ListenSocket;
class Server;

class Connection : public IEventHandler {
public:
	enum State { READING, WRITING, CLOSING };

	Connection(Server& server, int fd, const std::string& ip, int port,
	           const ListenSocket* listener);
	virtual ~Connection();

	virtual int getFd() const;
	virtual uint32_t getDesiredEvents() const;
	virtual bool handleEvent(uint32_t events);
	virtual bool isTimedOut(std::time_t now, std::time_t timeoutSec) const;
	virtual void onTimeout();

	void queueResponse(const std::string& data, bool closeAfter);
	void touch();

	const std::string& getIp() const;
	int getPort() const;
	const ListenSocket* getListenSocket() const;

private:
	enum { READ_BUFFER_SIZE = 8192 };

	Connection(const Connection&);
	Connection& operator=(const Connection&);

	bool handleRead();
	bool handleWrite();
	void processRequest();

	int _fd;
	std::string _ip;
	int _port;
	Server& _server;
	const ListenSocket* _listenSocket;
	std::string _readBuffer;
	std::string _writeBuffer;
	std::size_t _writeOffset;
	State _state;
	std::time_t _lastActivity;
	IRequestHandler* _requestHandler;
};

#endif
