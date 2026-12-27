#ifndef CGISESSION_HPP
#define CGISESSION_HPP

#include "cgi/CgiHandler.hpp"
#include "config/ServerConfig.hpp"
#include "http/HttpResponse.hpp"
#include "server/IEventHandler.hpp"
#include <ctime>
#include <string>

class Server;

class ICgiListener {
public:
	virtual ~ICgiListener() {}
	virtual void onCgiComplete(const HttpResponse& response) = 0;
};

class CgiSession {
public:
	CgiSession(Server& server, const ServerConfig& serverConfig,
	           ICgiListener* listener,
	           int timeoutSec = CgiHandler::DEFAULT_TIMEOUT_SEC);
	~CgiSession();

	void start(const std::string& interpreter,
	           const CgiHandler::Request& request);
	void cancel();

	bool isCompleted() const;
	pid_t getPid() const;
	int getStdinFd() const;
	int getStdoutFd() const;

private:
	class PipeHandler : public IEventHandler {
	public:
		PipeHandler(CgiSession& session, int fd, bool isStdin);
		virtual ~PipeHandler();

		virtual int getFd() const;
		virtual uint32_t getDesiredEvents() const;
		virtual bool handleEvent(uint32_t events);
		virtual bool isTimedOut(std::time_t now, std::time_t timeoutSec) const;
		virtual void onTimeout();

	private:
		PipeHandler(const PipeHandler&);
		PipeHandler& operator=(const PipeHandler&);

		CgiSession& _session;
		int _fd;
		bool _isStdin;
	};

	CgiSession(const CgiSession&);
	CgiSession& operator=(const CgiSession&);

	void onStdinWritable();
	void onStdinDone();
	void onStdoutReadable();
	void onTimeout();
	bool hasTimedOut(std::time_t now) const;
	void registerPipe(int fd, bool isStdin, int& registeredSlot);
	void detachPipe(int& registeredSlot);
	void detachPipes();
	void finish(bool timedOut);

	Server& _server;
	const ServerConfig& _serverConfig;
	ICgiListener* _listener;
	CgiHandler _cgi;
	int _timeoutSec;
	int _registeredStdinFd;
	int _registeredStdoutFd;
	bool _completed;
};

#endif
