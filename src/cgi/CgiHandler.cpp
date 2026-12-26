#include "cgi/CgiHandler.hpp"
#include "utils/Utils.hpp"
#include <cctype>
#include <cstdlib>
#include <fcntl.h>
#include <iostream>
#include <signal.h>
#include <sstream>
#include <stdexcept>
#include <sys/wait.h>
#include <unistd.h>

CgiHandler::Request::Request() : serverPort(0), serverProtocol("HTTP/1.1") {}

CgiHandler::Response::Response() : statusCode(200), statusReason("OK") {}

CgiHandler::CgiHandler()
    : _pid(-1)
    , _stdinFd(-1)
    , _stdoutFd(-1)
    , _input()
    , _inputOffset(0)
    , _rawOutput()
    , _startTime(0)
    , _finished(false)
    , _failed(false) {}

CgiHandler::~CgiHandler() {
	terminate();
}

void CgiHandler::start(const std::string& interpreter, const Request& request) {
	terminate();
	_input.clear();
	_inputOffset = 0;
	_rawOutput.clear();
	_finished = false;
	_failed = false;

	if (interpreter.empty()) {
		throw std::runtime_error("Empty CGI interpreter");
	}
	std::string scriptDir;
	std::string scriptBase;
	splitPath(request.scriptFilename, scriptDir, scriptBase);
	if (scriptBase.empty()) {
		throw std::runtime_error("Invalid CGI script path");
	}

	std::string interpreterCopy = interpreter;
	std::vector<std::string> envStrings = buildEnvStrings(request, scriptBase);
	std::vector<char*> envp;
	envp.reserve(envStrings.size() + 1);
	for (std::size_t i = 0; i < envStrings.size(); ++i) {
		envp.push_back(&envStrings[i][0]);
	}
	envp.push_back(NULL);

	char* argv[3];
	argv[0] = &interpreterCopy[0];
	argv[1] = &scriptBase[0];
	argv[2] = NULL;

	int inPipe[2];
	int outPipe[2];
	if (pipe(inPipe) < 0) {
		throw std::runtime_error("Failed to create CGI stdin pipe");
	}
	if (pipe(outPipe) < 0) {
		close(inPipe[0]);
		close(inPipe[1]);
		throw std::runtime_error("Failed to create CGI stdout pipe");
	}

	std::cout.flush();
	std::cerr.flush();

	const pid_t pid = fork();
	if (pid < 0) {
		close(inPipe[0]);
		close(inPipe[1]);
		close(outPipe[0]);
		close(outPipe[1]);
		throw std::runtime_error("Failed to fork CGI process");
	}

	if (pid == 0) {
		close(inPipe[1]);
		close(outPipe[0]);
		if (dup2(inPipe[0], STDIN_FILENO) < 0 ||
		    dup2(outPipe[1], STDOUT_FILENO) < 0) {
			std::exit(127);
		}
		close(inPipe[0]);
		close(outPipe[1]);
		if (!scriptDir.empty() && chdir(scriptDir.c_str()) < 0) {
			std::exit(127);
		}
		execve(argv[0], argv, &envp[0]);
		std::exit(127);
	}

	close(inPipe[0]);
	close(outPipe[1]);
	configureParentFd(inPipe[1]);
	configureParentFd(outPipe[0]);

	_pid = pid;
	_stdoutFd = outPipe[0];
	_startTime = std::time(NULL);
	if (request.body.empty()) {
		close(inPipe[1]);
		_stdinFd = -1;
	} else {
		_stdinFd = inPipe[1];
		_input = request.body;
	}
}

int CgiHandler::getStdinFd() const {
	return _stdinFd;
}

int CgiHandler::getStdoutFd() const {
	return _stdoutFd;
}

pid_t CgiHandler::getPid() const {
	return _pid;
}

void CgiHandler::writeInput() {
	if (_stdinFd < 0) return;
	if (_inputOffset >= _input.size()) {
		closeFd(_stdinFd);
		return;
	}
	const ssize_t written = write(_stdinFd, _input.data() + _inputOffset,
	                              _input.size() - _inputOffset);
	if (written <= 0) {
		if (written < 0) _failed = true;
		closeFd(_stdinFd);
		return;
	}
	_inputOffset += static_cast<std::size_t>(written);
	if (_inputOffset >= _input.size()) {
		closeFd(_stdinFd);
	}
}

void CgiHandler::readOutput() {
	if (_stdoutFd < 0) return;
	char buffer[READ_BUFFER_SIZE];
	const ssize_t bytes = read(_stdoutFd, buffer, sizeof(buffer));
	if (bytes <= 0) {
		if (bytes < 0) _failed = true;
		closeFd(_stdinFd);
		closeFd(_stdoutFd);
		reap();
		_finished = true;
		return;
	}
	_rawOutput.append(buffer, static_cast<std::size_t>(bytes));
}

bool CgiHandler::isFinished() const {
	return _finished;
}

bool CgiHandler::hasFailed() const {
	return _failed;
}

bool CgiHandler::hasTimedOut(std::time_t now, int timeoutSeconds) const {
	if (_finished || _pid <= 0) return false;
	return now - _startTime >= timeoutSeconds;
}

void CgiHandler::reap() {
	if (_pid <= 0) return;
	int status = 0;
	const pid_t result = waitpid(_pid, &status, WNOHANG);
	if (result > 0) {
		if ((WIFEXITED(status) && WEXITSTATUS(status) != 0) ||
		    WIFSIGNALED(status)) {
			_failed = true;
		}
		_pid = -1;
	} else if (result < 0) {
		_pid = -1;
	}
}

void CgiHandler::terminate() {
	closeFd(_stdinFd);
	closeFd(_stdoutFd);
	if (_pid > 0) {
		int status = 0;
		if (waitpid(_pid, &status, WNOHANG) == 0) {
			kill(_pid, SIGKILL);
			waitpid(_pid, &status, 0);
		}
		_pid = -1;
	}
	_finished = true;
}

CgiHandler::Response CgiHandler::buildResponse() const {
	if (_failed && _rawOutput.empty()) {
		return badGateway();
	}
	const std::size_t crlfPos = _rawOutput.find("\r\n\r\n");
	const std::size_t lfPos = _rawOutput.find("\n\n");
	std::size_t sepPos = std::string::npos;
	std::size_t sepLen = 0;
	if (crlfPos != std::string::npos &&
	    (lfPos == std::string::npos || crlfPos <= lfPos)) {
		sepPos = crlfPos;
		sepLen = 4;
	} else if (lfPos != std::string::npos) {
		sepPos = lfPos;
		sepLen = 2;
	} else {
		return badGateway();
	}
	if (sepPos == 0) {
		return badGateway();
	}

	Response response;
	response.body = _rawOutput.substr(sepPos + sepLen);
	const std::string headerBlock = _rawOutput.substr(0, sepPos);
	std::size_t start = 0;
	while (start < headerBlock.size()) {
		std::size_t end = headerBlock.find('\n', start);
		if (end == std::string::npos) end = headerBlock.size();
		std::string line = headerBlock.substr(start, end - start);
		if (!line.empty() && line[line.size() - 1] == '\r') {
			line.erase(line.size() - 1);
		}
		const std::size_t colon = line.find(':');
		if (colon == std::string::npos) {
			return badGateway();
		}
		const std::string name = trimWhitespace(line.substr(0, colon));
		const std::string value = trimWhitespace(line.substr(colon + 1));
		if (name.empty()) {
			return badGateway();
		}
		if (toLowerCase(name) == "status") {
			if (!parseStatusHeader(value, response.statusCode,
			                       response.statusReason)) {
				return badGateway();
			}
		} else {
			response.headers.push_back(std::make_pair(name, value));
		}
		start = end + 1;
	}
	return response;
}

void CgiHandler::closeFd(int& fd) {
	if (fd >= 0) {
		close(fd);
		fd = -1;
	}
}

void CgiHandler::configureParentFd(int fd) {
	fcntl(fd, F_SETFL, O_NONBLOCK);
	fcntl(fd, F_SETFD, FD_CLOEXEC);
}

void CgiHandler::splitPath(const std::string& path, std::string& dir,
                           std::string& base) {
	const std::size_t slash = path.rfind('/');
	if (slash == std::string::npos) {
		dir.clear();
		base = path;
	} else if (slash == 0) {
		dir = "/";
		base = path.substr(1);
	} else {
		dir = path.substr(0, slash);
		base = path.substr(slash + 1);
	}
}

std::string CgiHandler::toHeaderEnvKey(const std::string& name) {
	std::string key = "HTTP_";
	key.reserve(5 + name.size());
	for (std::size_t i = 0; i < name.size(); ++i) {
		const unsigned char ch = static_cast<unsigned char>(name[i]);
		if (ch == '-') {
			key += '_';
		} else {
			key += static_cast<char>(std::toupper(ch));
		}
	}
	return key;
}

std::vector<std::string>
CgiHandler::buildEnvStrings(const Request& request,
                            const std::string& scriptBase) {
	std::vector<std::string> env;
	env.push_back("GATEWAY_INTERFACE=CGI/1.1");
	env.push_back("REDIRECT_STATUS=200");
	env.push_back("SERVER_PROTOCOL=" + request.serverProtocol);
	env.push_back("REQUEST_METHOD=" + request.method);
	env.push_back("QUERY_STRING=" + request.queryString);
	env.push_back("SCRIPT_NAME=" + request.scriptName);
	if (!request.scriptFilename.empty() && request.scriptFilename[0] == '/') {
		env.push_back("SCRIPT_FILENAME=" + request.scriptFilename);
	} else {
		env.push_back("SCRIPT_FILENAME=" + scriptBase);
	}
	env.push_back("PATH_INFO=" + request.pathInfo);
	env.push_back("SERVER_NAME=" + request.serverName);
	env.push_back("SERVER_PORT=" + Utils::toString(request.serverPort));
	env.push_back("REMOTE_ADDR=" + request.remoteAddr);
	env.push_back("CONTENT_TYPE=" + request.contentType);
	env.push_back("CONTENT_LENGTH=" + Utils::toString(request.body.size()));
	for (std::size_t i = 0; i < request.headers.size(); ++i) {
		const std::string lower = toLowerCase(request.headers[i].first);
		if (lower == "content-type" || lower == "content-length") continue;
		env.push_back(toHeaderEnvKey(request.headers[i].first) + "=" +
		              request.headers[i].second);
	}
	return env;
}

std::string CgiHandler::trimWhitespace(const std::string& value) {
	std::size_t start = 0;
	while (start < value.size() &&
	       (value[start] == ' ' || value[start] == '\t')) {
		++start;
	}
	std::size_t end = value.size();
	while (end > start && (value[end - 1] == ' ' || value[end - 1] == '\t')) {
		--end;
	}
	return value.substr(start, end - start);
}

std::string CgiHandler::toLowerCase(const std::string& value) {
	std::string result;
	result.reserve(value.size());
	for (std::size_t i = 0; i < value.size(); ++i) {
		result += static_cast<char>(
		    std::tolower(static_cast<unsigned char>(value[i])));
	}
	return result;
}

bool CgiHandler::parseStatusHeader(const std::string& value, int& code,
                                   std::string& reason) {
	std::istringstream iss(value);
	int parsed = 0;
	if (!(iss >> parsed) || parsed < 100 || parsed > 599) {
		return false;
	}
	std::string rest;
	std::getline(iss, rest);
	code = parsed;
	reason = trimWhitespace(rest);
	return true;
}

CgiHandler::Response CgiHandler::badGateway() {
	Response response;
	response.statusCode = 502;
	response.statusReason = "Bad Gateway";
	return response;
}
