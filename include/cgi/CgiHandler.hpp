#ifndef CGIHANDLER_HPP
#define CGIHANDLER_HPP

#include "config/ServerConfig.hpp"
#include "http/HttpResponse.hpp"
#include <cstddef>
#include <ctime>
#include <string>
#include <sys/types.h>
#include <utility>
#include <vector>

class CgiHandler {
public:
	typedef std::pair<std::string, std::string> Header;
	typedef std::vector<Header> HeaderList;
	enum { DEFAULT_TIMEOUT_SEC = 5 };

	struct Request {
		std::string method;
		std::string queryString;
		std::string scriptFilename;
		std::string scriptName;
		std::string pathInfo;
		std::string contentType;
		std::string body;
		std::string remoteAddr;
		std::string serverName;
		int serverPort;
		std::string serverProtocol;
		HeaderList headers;

		Request();
	};

	struct Response {
		int statusCode;
		std::string statusReason;
		HeaderList headers;
		std::string body;

		Response();
	};

	CgiHandler();
	~CgiHandler();

	void start(const std::string& interpreter, const Request& request);
	int getStdinFd() const;
	int getStdoutFd() const;
	pid_t getPid() const;
	void writeInput();
	void readOutput();
	bool stepWrite();
	void closeStdin();
	bool stepRead();
	void finishRead();
	bool isFinished() const;
	bool hasFailed() const;
	bool hasTimedOut(std::time_t now, int timeoutSeconds) const;
	void reap();
	void terminate();
	Response buildResponse() const;

	static int validateScript(const std::string& base,
	                          const std::string& relativePath,
	                          std::string& resolvedPath);
	static HttpResponse toHttpResponse(const Response& cgiResponse,
	                                   const ServerConfig& server);

private:
	enum { READ_BUFFER_SIZE = 4096 };

	pid_t _pid;
	int _stdinFd;
	int _stdoutFd;
	std::string _input;
	std::size_t _inputOffset;
	std::string _rawOutput;
	std::time_t _startTime;
	bool _finished;
	bool _failed;

	CgiHandler(const CgiHandler&);
	CgiHandler& operator=(const CgiHandler&);

	static void closeFd(int& fd);
	static void configureParentFd(int fd);
	static void splitPath(const std::string& path, std::string& dir,
	                      std::string& base);
	static std::string toHeaderEnvKey(const std::string& name);
	static std::vector<std::string>
	buildEnvStrings(const Request& request, const std::string& scriptBase);
	static std::string trimWhitespace(const std::string& value);
	static std::string toLowerCase(const std::string& value);
	static bool parseStatusHeader(const std::string& value, int& code,
	                              std::string& reason);
	static Response badGateway();
};

#endif
