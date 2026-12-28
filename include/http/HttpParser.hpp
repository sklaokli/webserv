#ifndef HTTPPARSER_HPP
#define HTTPPARSER_HPP

#include "http/HttpRequest.hpp"
#include <cstddef>
#include <string>

class HttpParser {
public:
	enum State {
		STATE_REQUEST_LINE,
		STATE_HEADERS,
		STATE_BODY,
		STATE_CHUNKED,
		STATE_COMPLETE,
		STATE_ERROR
	};

	enum {
		DEFAULT_MAX_BODY_SIZE = 1048576,
		MAX_URI_LEN = 8192,
		MAX_REQUEST_LINE_LEN = 8256,
		MAX_HEADER_LINE_LEN = 8192,
		MAX_HEADER_BYTES = 32768,
		MAX_HEADER_COUNT = 100,
		MAX_CHUNK_LINE_LEN = 1024
	};

	explicit HttpParser(std::size_t maxBodySize = DEFAULT_MAX_BODY_SIZE);
	~HttpParser();

	std::size_t feed(const char* data, std::size_t len);
	std::size_t feed(const std::string& data);
	void reset();

	State getState() const;
	bool isComplete() const;
	bool hasError() const;
	bool areHeadersComplete() const;
	bool isPaused() const;
	int getErrorCode() const;

	void setMaxBodySize(std::size_t maxBodySize);
	std::size_t getMaxBodySize() const;
	void setPauseAfterHeaders(bool pause);

	const HttpRequest& getRequest() const;
	HttpRequest& getRequest();

private:
	enum ChunkState { CHUNK_SIZE, CHUNK_DATA, CHUNK_DATA_CRLF, CHUNK_TRAILERS };

	HttpParser(const HttpParser&);
	HttpParser& operator=(const HttpParser&);

	bool readLine(const char* data, std::size_t len, std::size_t& pos,
	              std::size_t maxLen, bool isRequestLine, std::string& lineOut);
	void parseRequestLine(const std::string& line);
	void parseTarget(const std::string& rawTarget);
	void parseHeaderLine(const std::string& line);
	void finalizeHeaders();
	void checkBodySizeLimit();
	void parseBody(const char* data, std::size_t len, std::size_t& pos);
	void parseChunked(const char* data, std::size_t len, std::size_t& pos);
	void parseChunkSizeLine(const std::string& line);
	void parseTrailerLine(const std::string& line);
	void fail(int statusCode);

	State _state;
	ChunkState _chunkState;
	int _errorCode;
	std::size_t _maxBodySize;
	bool _pauseAfterHeaders;
	bool _paused;
	bool _headersComplete;
	std::size_t _totalHeaderBytes;
	std::size_t _headerCount;
	std::size_t _hostCount;
	bool _sawContentLength;
	bool _sawTransferEncoding;
	std::size_t _bodyRemaining;
	std::size_t _chunkRemaining;
	int _chunkCrlfStep;
	std::string _lineBuffer;
	HttpRequest _request;
};

#endif
