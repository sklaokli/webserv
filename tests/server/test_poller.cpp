#include "server/Poller.hpp"
#include <cassert>
#include <fcntl.h>
#include <iostream>
#include <stdexcept>
#include <sys/epoll.h>
#include <unistd.h>
#include <vector>

static void testSingletonAndCloexec() {
	Poller& p1 = Poller::getInstance();
	Poller& p2 = Poller::getInstance();
	assert(&p1 == &p2);
	assert(p1.isOpen());
	assert(p1.getFd() >= 0);

	int flags = ::fcntl(p1.getFd(), F_GETFD);
	assert(flags >= 0);
	assert((flags & FD_CLOEXEC) != 0);
}

static void testAddWaitModifyRemove() {
	Poller& poller = Poller::getInstance();
	int pipefd[2];
	assert(::pipe(pipefd) == 0);

	std::vector<struct epoll_event> events;

	poller.add(pipefd[0], EPOLLIN);
	assert(poller.wait(events, 10) == 0);

	const char byte = 'x';
	assert(::write(pipefd[1], &byte, 1) == 1);

	int ready = poller.wait(events, 100);
	assert(ready == 1);
	assert(events[0].data.fd == pipefd[0]);
	assert((events[0].events & EPOLLIN) != 0);

	char buf = 0;
	assert(::read(pipefd[0], &buf, 1) == 1);
	assert(buf == 'x');

	poller.add(pipefd[1], EPOLLIN);
	poller.modify(pipefd[1], EPOLLOUT);
	ready = poller.wait(events, 100);
	assert(ready == 1);
	assert(events[0].data.fd == pipefd[1]);
	assert((events[0].events & EPOLLOUT) != 0);

	poller.remove(pipefd[0]);
	poller.remove(pipefd[1]);
	assert(poller.wait(events, 10) == 0);

	::close(pipefd[0]);
	::close(pipefd[1]);
}

static void testErrorHandlingAndClose() {
	Poller& poller = Poller::getInstance();
	bool threw = false;
	try {
		poller.add(-1, EPOLLIN);
	} catch (const std::runtime_error&) {
		threw = true;
	}
	assert(threw);

	int pipefd[2];
	assert(::pipe(pipefd) == 0);
	poller.add(pipefd[0], EPOLLIN);

	threw = false;
	try {
		poller.add(pipefd[0], EPOLLIN);
	} catch (const std::runtime_error&) {
		threw = true;
	}
	assert(threw);

	poller.remove(pipefd[0]);
	::close(pipefd[0]);
	::close(pipefd[1]);

	poller.close();
	poller.close();
	assert(!poller.isOpen());
	assert(poller.getFd() == -1);

	std::vector<struct epoll_event> events;
	threw = false;
	try {
		poller.wait(events, 10);
	} catch (const std::runtime_error&) {
		threw = true;
	}
	assert(threw);

	poller.open();
	assert(poller.isOpen());
	assert(poller.getFd() >= 0);
	poller.close();
}

int main() {
	testSingletonAndCloexec();
	testAddWaitModifyRemove();
	testErrorHandlingAndClose();
	std::cout << "[test_poller] All tests passed." << std::endl;
	return 0;
}
