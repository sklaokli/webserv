#ifndef IEVENTHANDLER_HPP
#define IEVENTHANDLER_HPP

#include <ctime>
#include <sys/epoll.h>

class IEventHandler {
public:
	virtual ~IEventHandler() {}
	virtual int getFd() const = 0;
	virtual uint32_t getDesiredEvents() const = 0;
	virtual bool handleEvent(uint32_t events) = 0;
	virtual bool isTimedOut(std::time_t now, std::time_t timeoutSec) const = 0;
	virtual void onTimeout() = 0;
};

#endif
