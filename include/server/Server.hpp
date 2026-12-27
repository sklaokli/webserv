#ifndef SERVER_HPP
#define SERVER_HPP

#include <ctime>
#include <map>
#include <set>
#include <string>
#include <sys/epoll.h>
#include <vector>

class Config;
class IEventHandler;
class ListenSocket;

class Server {
public:
	explicit Server(const Config& config);
	virtual ~Server();

	void run();
	void pollOnce(int timeoutMs);
	void shutdown();

	void registerHandler(IEventHandler* handler);
	void detachHandler(int fd);
	void onAccept(int fd, const std::string& ip, int port,
	              const ListenSocket* listener);
	void scheduleClose(int fd);
	void syncEvents(int fd);

protected:
	virtual IEventHandler* createConnection(int fd, const std::string& ip,
	                                        int port,
	                                        const ListenSocket* listener);

private:
	enum {
		MAX_EVENTS = 1024,
		MAX_CONNECTIONS = 512,
		EPOLL_TIMEOUT_MS = 1000,
		CLIENT_TIMEOUT_SEC = 60
	};

	Server(const Server&);
	Server& operator=(const Server&);

	void initSignals();
	void initSockets();
	void flushPendingCloses();
	void checkTimeouts();
	void reapZombies();

	const Config& _config;
	std::map<int, IEventHandler*> _handlers;
	std::map<int, uint32_t> _registeredEvents;
	std::set<int> _listenerFds;
	std::vector<struct epoll_event> _events;
	std::vector<int> _pendingClose;
	std::vector<IEventHandler*> _pendingDelete;
	std::time_t _lastTimeoutCheck;
};

#endif
