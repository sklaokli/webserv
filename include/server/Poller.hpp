#ifndef POLLER_HPP
#define POLLER_HPP

#include <sys/epoll.h>
#include <vector>

class Poller {
public:
	static Poller& getInstance();

	void open();
	void add(int fd, uint32_t events);
	void modify(int fd, uint32_t events);
	void remove(int fd);
	int wait(std::vector<struct epoll_event>& outEvents, int timeoutMs);
	void close();

	int getFd() const;
	bool isOpen() const;

private:
	enum { DEFAULT_MAX_EVENTS = 1024 };

	Poller();
	~Poller();
	Poller(const Poller&);
	Poller& operator=(const Poller&);

	void ctl(int op, const char* opName, int fd, uint32_t events);

	int _epollFd;
};

#endif
