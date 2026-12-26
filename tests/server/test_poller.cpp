#include "common/TestHarness.hpp"
#include "server/Poller.hpp"
#include <fcntl.h>
#include <stdexcept>
#include <sys/epoll.h>
#include <unistd.h>
#include <vector>

using TestHarness::beginCase;
using TestHarness::checkBool;
using TestHarness::checkInt;
using TestHarness::endCase;

static void testSingletonAndCloexec() {
	beginCase("singleton_and_cloexec");
	Poller& p1 = Poller::getInstance();
	Poller& p2 = Poller::getInstance();
	checkBool(&p1 == &p2, true, "singleton identity");
	checkBool(p1.isOpen(), true, "isOpen");
	checkBool(p1.getFd() >= 0, true, "valid epoll fd");

	const int flags = ::fcntl(p1.getFd(), F_GETFD);
	checkBool(flags >= 0 && (flags & FD_CLOEXEC) != 0, true, "FD_CLOEXEC set");
	endCase();
}

static void testAddWaitModifyRemove() {
	beginCase("add_wait_modify_remove");
	Poller& poller = Poller::getInstance();
	int pipefd[2];
	checkInt(::pipe(pipefd), 0, "pipe created");

	std::vector<struct epoll_event> events;

	poller.add(pipefd[0], EPOLLIN);
	checkInt(poller.wait(events, 10), 0, "idle wait returns 0");

	const char byte = 'x';
	checkInt(static_cast<int>(::write(pipefd[1], &byte, 1)), 1, "write pipe");

	int ready = poller.wait(events, 100);
	checkBool(ready == 1 && events[0].data.fd == pipefd[0] &&
	              (events[0].events & EPOLLIN) != 0,
	          true, "EPOLLIN triggered");

	char buf = 0;
	checkBool(::read(pipefd[0], &buf, 1) == 1 && buf == 'x', true,
	          "read byte matches");

	poller.add(pipefd[1], EPOLLIN);
	poller.modify(pipefd[1], EPOLLOUT);
	ready = poller.wait(events, 100);
	checkBool(ready == 1 && events[0].data.fd == pipefd[1] &&
	              (events[0].events & EPOLLOUT) != 0,
	          true, "EPOLLOUT after modify");

	poller.remove(pipefd[0]);
	poller.remove(pipefd[1]);
	checkInt(poller.wait(events, 10), 0, "no events after remove");

	::close(pipefd[0]);
	::close(pipefd[1]);
	endCase();
}

static void testErrorHandlingAndClose() {
	beginCase("errors_close_and_reopen");
	Poller& poller = Poller::getInstance();
	bool threw = false;
	try {
		poller.add(-1, EPOLLIN);
	} catch (const std::runtime_error&) {
		threw = true;
	}
	checkBool(threw, true, "add invalid fd throws");

	int pipefd[2];
	checkInt(::pipe(pipefd), 0, "pipe created");
	poller.add(pipefd[0], EPOLLIN);

	threw = false;
	try {
		poller.add(pipefd[0], EPOLLIN);
	} catch (const std::runtime_error&) {
		threw = true;
	}
	checkBool(threw, true, "duplicate add throws");

	poller.remove(pipefd[0]);
	::close(pipefd[0]);
	::close(pipefd[1]);

	poller.close();
	poller.close();
	checkBool(!poller.isOpen() && poller.getFd() == -1, true,
	          "idempotent close");

	std::vector<struct epoll_event> events;
	threw = false;
	try {
		poller.wait(events, 10);
	} catch (const std::runtime_error&) {
		threw = true;
	}
	checkBool(threw, true, "wait after close throws");

	poller.open();
	checkBool(poller.isOpen() && poller.getFd() >= 0, true,
	          "reopen after close");
	poller.close();
	endCase();
}

int main(int argc, char** argv) {
	if (!TestHarness::parseArgs(argc, argv)) return 2;

	TestHarness::beginSuite("webserv poller", 24, 24);
	testSingletonAndCloexec();
	testAddWaitModifyRemove();
	testErrorHandlingAndClose();
	return TestHarness::finishSuite();
}
