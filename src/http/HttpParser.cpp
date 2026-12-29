#include "http/HttpParser.hpp"
#include "utils/Utils.hpp"
#include <cctype>
#include <limits>

namespace {
bool isTokenChar(unsigned char c) {
	if (c >= 'a' && c <= 'z') return true;
	if (c >= 'A' && c <= 'Z') return true;
	if (c >= '0' && c <= '9') return true;
	switch (c) {
		case '!':
		case '#':
		case '$':
		case '%':
		case '&':
		case '\'':
		case '*':
		case '+':
		case '-':
		case '.':
		case '^':
		case '_':
		case '`':
		case '|':
		case '~':
			return true;
		default:
			return false;
	}
}

bool isToken(const std::string& s) {
	if (s.empty()) return false;
	for (std::size_t i = 0; i < s.size(); ++i) {
		if (!isTokenChar(static_cast<unsigned char>(s[i]))) return false;
	}
	return true;
}

bool isSupportedMethod(const std::string& method) {
	return method == "GET" || method == "POST" || method == "DELETE" ||
	       method == "HEAD" || method == "PUT";
}

bool isValidVersionFormat(const std::string& version) {
	if (version.size() != 8) return false;
	if (version.compare(0, 5, "HTTP/") != 0) return false;
	return std::isdigit(static_cast<unsigned char>(version[5])) &&
	       version[6] == '.' &&
	       std::isdigit(static_cast<unsigned char>(version[7]));
}

int hexDigit(unsigned char c) {
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

bool isHeaderValueValid(const std::string& value) {
	for (std::size_t i = 0; i < value.size(); ++i) {
		const unsigned char c = static_cast<unsigned char>(value[i]);
		if ((c < 32 && c != '\t') || c == 127) return false;
	}
	return true;
}

bool isValidPort(const std::string& portStr) {
	if (portStr.empty()) return false;
	unsigned long port = 0;
	for (std::size_t i = 0; i < portStr.size(); ++i) {
		const unsigned char c = static_cast<unsigned char>(portStr[i]);
		if (!std::isdigit(c)) return false;
		port = port * 10 + static_cast<unsigned long>(c - '0');
		if (port > 65535UL) return false;
	}
	return port >= 1UL;
}

bool isRegNameChar(unsigned char c) {
	if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
	    (c >= '0' && c <= '9')) {
		return true;
	}
	switch (c) {
		case '-':
		case '.':
		case '_':
		case '~':
		case '!':
		case '$':
		case '&':
		case '\'':
		case '(':
		case ')':
		case '*':
		case '+':
		case ',':
		case ';':
		case '=':
			return true;
		default:
			return false;
	}
}

bool isValidRegName(const std::string& name) {
	if (name.empty()) return false;
	for (std::size_t i = 0; i < name.size(); ++i) {
		const unsigned char c = static_cast<unsigned char>(name[i]);
		if (c == '%') {
			if (i + 2 >= name.size()) return false;
			if (hexDigit(static_cast<unsigned char>(name[i + 1])) < 0 ||
			    hexDigit(static_cast<unsigned char>(name[i + 2])) < 0) {
				return false;
			}
			i += 2;
		} else if (!isRegNameChar(c)) {
			return false;
		}
	}
	return true;
}

bool isValidHost(const std::string& value) {
	if (value.empty()) return false;
	if (value[0] == '[') {
		const std::size_t closeBracket = value.find(']');
		if (closeBracket == std::string::npos || closeBracket <= 1) {
			return false;
		}
		for (std::size_t i = 1; i < closeBracket; ++i) {
			const unsigned char c = static_cast<unsigned char>(value[i]);
			const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
			                (c >= 'A' && c <= 'F') || c == ':' || c == '.';
			if (!ok) return false;
		}
		if (closeBracket + 1 == value.size()) return true;
		if (value[closeBracket + 1] != ':') return false;
		return isValidPort(value.substr(closeBracket + 2));
	}
	const std::size_t colon = value.find(':');
	if (colon == std::string::npos) return isValidRegName(value);
	if (value.find(':', colon + 1) != std::string::npos) return false;
	return isValidRegName(value.substr(0, colon)) &&
	       isValidPort(value.substr(colon + 1));
}

bool parseDecimalSize(const std::string& str, std::size_t& out) {
	if (str.empty()) return false;
	const std::size_t maxVal = std::numeric_limits<std::size_t>::max();
	std::size_t value = 0;
	for (std::size_t i = 0; i < str.size(); ++i) {
		const unsigned char c = static_cast<unsigned char>(str[i]);
		if (c < '0' || c > '9') return false;
		const std::size_t digit = static_cast<std::size_t>(c - '0');
		if (value > (maxVal - digit) / 10) return false;
		value = value * 10 + digit;
	}
	out = value;
	return true;
}

bool parseHexSize(const std::string& str, std::size_t& out) {
	if (str.empty()) return false;
	const std::size_t maxVal = std::numeric_limits<std::size_t>::max();
	std::size_t value = 0;
	for (std::size_t i = 0; i < str.size(); ++i) {
		const int d = hexDigit(static_cast<unsigned char>(str[i]));
		if (d < 0) return false;
		const std::size_t digit = static_cast<std::size_t>(d);
		if (value > (maxVal - digit) / 16) return false;
		value = value * 16 + digit;
	}
	out = value;
	return true;
}

bool percentDecode(const std::string& raw, std::string& out) {
	out.clear();
	out.reserve(raw.size());
	for (std::size_t i = 0; i < raw.size(); ++i) {
		unsigned char c = static_cast<unsigned char>(raw[i]);
		if (c == '%') {
			if (i + 2 >= raw.size()) return false;
			const int hi = hexDigit(static_cast<unsigned char>(raw[i + 1]));
			const int lo = hexDigit(static_cast<unsigned char>(raw[i + 2]));
			if (hi < 0 || lo < 0) return false;
			c = static_cast<unsigned char>((hi << 4) | lo);
			i += 2;
		}
		if (c < 32 || c == 127) return false;
		out += static_cast<char>(c);
	}
	return true;
}

int classifyRequestLineOverflow(const std::string& buffered, const char* data,
                                std::size_t sliceLen, std::size_t maxLen) {
	std::size_t spaceCount = 0;
	std::string method;
	bool methodAllToken = true;
	std::size_t targetLen = 0;
	std::size_t scanned = 0;
	const std::size_t limit = maxLen + 2;

	for (std::size_t i = 0;
	     i < buffered.size() && scanned < limit && spaceCount < 2; ++i) {
		const unsigned char c = static_cast<unsigned char>(buffered[i]);
		++scanned;
		if (c == ' ') {
			++spaceCount;
		} else if (spaceCount == 0) {
			if (!isTokenChar(c)) methodAllToken = false;
			if (method.size() <= 16) method += static_cast<char>(c);
		} else if (spaceCount == 1) {
			++targetLen;
		}
	}
	if (data != NULL) {
		for (std::size_t i = 0;
		     i < sliceLen && scanned < limit && spaceCount < 2; ++i) {
			const unsigned char c = static_cast<unsigned char>(data[i]);
			++scanned;
			if (c == ' ') {
				++spaceCount;
			} else if (spaceCount == 0) {
				if (!isTokenChar(c)) methodAllToken = false;
				if (method.size() <= 16) method += static_cast<char>(c);
			} else if (spaceCount == 1) {
				++targetLen;
			}
		}
	}

	if (spaceCount == 0) return methodAllToken ? 501 : 400;
	if (method.empty() || !methodAllToken) return 400;
	if (!isSupportedMethod(method)) return 501;
	if (spaceCount == 1) return 414;
	if (targetLen == 0) return 400;
	if (targetLen > HttpParser::MAX_URI_LEN) return 414;
	return 400;
}

std::string trimTrailingOws(const std::string& s) {
	std::size_t end = s.size();
	while (end > 0 && (s[end - 1] == ' ' || s[end - 1] == '\t')) {
		--end;
	}
	return s.substr(0, end);
}
} // namespace

HttpParser::HttpParser(std::size_t maxBodySize)
    : _state(STATE_REQUEST_LINE)
    , _chunkState(CHUNK_SIZE)
    , _errorCode(0)
    , _maxBodySize(maxBodySize)
    , _pauseAfterHeaders(false)
    , _paused(false)
    , _headersComplete(false)
    , _totalHeaderBytes(0)
    , _headerCount(0)
    , _hostCount(0)
    , _sawContentLength(false)
    , _sawTransferEncoding(false)
    , _bodyRemaining(0)
    , _chunkRemaining(0)
    , _chunkCrlfStep(0)
    , _lineBuffer()
    , _request() {}

HttpParser::~HttpParser() {}

std::size_t HttpParser::feed(const char* data, std::size_t len) {
	if (_state == STATE_COMPLETE || _state == STATE_ERROR) return 0;
	if (_paused) {
		_paused = false;
		checkBodySizeLimit();
		if (_state == STATE_ERROR) return 0;
	}
	if (data == NULL || len == 0) return 0;

	std::size_t pos = 0;
	while (pos < len && _state != STATE_COMPLETE && _state != STATE_ERROR &&
	       !_paused) {
		if (_state == STATE_REQUEST_LINE) {
			std::string line;
			if (!readLine(data, len, pos, MAX_REQUEST_LINE_LEN, true, line)) {
				continue;
			}
			parseRequestLine(line);
		} else if (_state == STATE_HEADERS) {
			std::string line;
			if (!readLine(data, len, pos, MAX_HEADER_LINE_LEN, false, line)) {
				continue;
			}
			if (line.empty()) {
				finalizeHeaders();
			} else {
				parseHeaderLine(line);
			}
		} else if (_state == STATE_BODY) {
			parseBody(data, len, pos);
		} else if (_state == STATE_CHUNKED) {
			parseChunked(data, len, pos);
		}
	}
	return pos;
}

std::size_t HttpParser::feed(const std::string& data) {
	return feed(data.data(), data.size());
}

void HttpParser::reset() {
	_state = STATE_REQUEST_LINE;
	_chunkState = CHUNK_SIZE;
	_errorCode = 0;
	_paused = false;
	_headersComplete = false;
	_totalHeaderBytes = 0;
	_headerCount = 0;
	_hostCount = 0;
	_sawContentLength = false;
	_sawTransferEncoding = false;
	_bodyRemaining = 0;
	_chunkRemaining = 0;
	_chunkCrlfStep = 0;
	_lineBuffer.clear();
	_request.clear();
}

HttpParser::State HttpParser::getState() const {
	return _state;
}

bool HttpParser::isComplete() const {
	return _state == STATE_COMPLETE;
}

bool HttpParser::hasError() const {
	return _state == STATE_ERROR;
}

bool HttpParser::areHeadersComplete() const {
	return _headersComplete;
}

bool HttpParser::isPaused() const {
	return _paused;
}

int HttpParser::getErrorCode() const {
	return _errorCode;
}

void HttpParser::setMaxBodySize(std::size_t maxBodySize) {
	_maxBodySize = maxBodySize;
}

std::size_t HttpParser::getMaxBodySize() const {
	return _maxBodySize;
}

void HttpParser::setPauseAfterHeaders(bool pause) {
	_pauseAfterHeaders = pause;
}

const HttpRequest& HttpParser::getRequest() const {
	return _request;
}

HttpRequest& HttpParser::getRequest() {
	return _request;
}

bool HttpParser::readLine(const char* data, std::size_t len, std::size_t& pos,
                          std::size_t maxLen, bool isRequestLine,
                          std::string& lineOut) {
	std::size_t lfPos = len;
	bool found = false;
	for (std::size_t i = pos; i < len; ++i) {
		if (data[i] == '\n') {
			lfPos = i;
			found = true;
			break;
		}
	}
	const std::size_t sliceEnd = found ? (lfPos + 1) : len;
	const std::size_t sliceLen = sliceEnd - pos;

	if (_lineBuffer.size() + sliceLen > maxLen + 2) {
		if (isRequestLine) {
			fail(classifyRequestLineOverflow(_lineBuffer, data + pos, sliceLen,
			                                 maxLen));
		} else if (_state == STATE_HEADERS ||
		           (_state == STATE_CHUNKED && _chunkState == CHUNK_TRAILERS)) {
			fail(431);
		} else {
			fail(400);
		}
		return false;
	}

	_lineBuffer.append(data + pos, sliceLen);
	pos = sliceEnd;
	if (!found) return false;

	if (_lineBuffer.size() < 2 || _lineBuffer[_lineBuffer.size() - 2] != '\r') {
		fail(400);
		return false;
	}
	lineOut.assign(_lineBuffer.data(), _lineBuffer.size() - 2);
	_lineBuffer.clear();

	if (lineOut.size() > maxLen) {
		if (isRequestLine) {
			fail(classifyRequestLineOverflow(lineOut, NULL, 0, maxLen));
		} else if (_state == STATE_HEADERS ||
		           (_state == STATE_CHUNKED && _chunkState == CHUNK_TRAILERS)) {
			fail(431);
		} else {
			fail(400);
		}
		return false;
	}
	if (lineOut.find('\r') != std::string::npos) {
		fail(400);
		return false;
	}
	return true;
}

void HttpParser::parseRequestLine(const std::string& line) {
	if (line.empty()) {
		fail(400);
		return;
	}
	const std::size_t sp1 = line.find(' ');
	if (sp1 == std::string::npos || sp1 == 0) {
		fail(400);
		return;
	}
	const std::size_t sp2 = line.find(' ', sp1 + 1);
	if (sp2 == std::string::npos || sp2 == sp1 + 1) {
		fail(400);
		return;
	}
	if (line.find(' ', sp2 + 1) != std::string::npos ||
	    sp2 + 1 >= line.size()) {
		fail(400);
		return;
	}

	const std::string method = line.substr(0, sp1);
	const std::string rawTarget = line.substr(sp1 + 1, sp2 - sp1 - 1);
	const std::string version = line.substr(sp2 + 1);

	if (!isToken(method)) {
		fail(400);
		return;
	}
	if (!isSupportedMethod(method)) {
		fail(501);
		return;
	}

	parseTarget(rawTarget);
	if (_state == STATE_ERROR) return;

	if (!isValidVersionFormat(version)) {
		fail(400);
		return;
	}
	if (version != "HTTP/1.0" && version != "HTTP/1.1") {
		fail(505);
		return;
	}

	_request.setMethod(method);
	_request.setVersion(version);
	_state = STATE_HEADERS;
}

void HttpParser::parseTarget(const std::string& rawTarget) {
	if (rawTarget.size() > MAX_URI_LEN) {
		fail(414);
		return;
	}
	if (rawTarget.empty() || rawTarget[0] != '/') {
		fail(400);
		return;
	}
	for (std::size_t i = 0; i < rawTarget.size(); ++i) {
		const unsigned char c = static_cast<unsigned char>(rawTarget[i]);
		if (c <= 32 || c >= 127 || c == '#' || c == '\\') {
			fail(400);
			return;
		}
	}

	_request.setRawTarget(rawTarget);

	const std::size_t qmark = rawTarget.find('?');
	const std::string rawPath =
	    (qmark == std::string::npos) ? rawTarget : rawTarget.substr(0, qmark);
	const std::string rawQuery =
	    (qmark == std::string::npos) ? "" : rawTarget.substr(qmark + 1);

	std::string decodedPath;
	if (!percentDecode(rawPath, decodedPath)) {
		fail(400);
		return;
	}
	_request.setPath(decodedPath);
	_request.setQuery(rawQuery);

	std::size_t start = 0;
	while (start < rawQuery.size()) {
		std::size_t amp = rawQuery.find('&', start);
		if (amp == std::string::npos) amp = rawQuery.size();
		if (amp > start) {
			const std::string pair = rawQuery.substr(start, amp - start);
			const std::size_t eq = pair.find('=');
			const std::string rawKey =
			    (eq == std::string::npos) ? pair : pair.substr(0, eq);
			const std::string rawVal =
			    (eq == std::string::npos) ? "" : pair.substr(eq + 1);
			std::string key;
			std::string val;
			if (!percentDecode(rawKey, key) || !percentDecode(rawVal, val)) {
				fail(400);
				return;
			}
			_request.setQueryParam(key, val);
		}
		start = amp + 1;
	}
}

void HttpParser::parseHeaderLine(const std::string& line) {
	_totalHeaderBytes += line.size() + 2;
	++_headerCount;
	if (_totalHeaderBytes > MAX_HEADER_BYTES ||
	    _headerCount > MAX_HEADER_COUNT) {
		fail(431);
		return;
	}
	if (line[0] == ' ' || line[0] == '\t') {
		fail(400);
		return;
	}
	const std::size_t colon = line.find(':');
	if (colon == std::string::npos || colon == 0) {
		fail(400);
		return;
	}
	const std::string rawName = line.substr(0, colon);
	if (!isToken(rawName)) {
		fail(400);
		return;
	}
	const std::string lowerName = Utils::toLower(rawName);
	const std::string value = Utils::trimWhitespace(line.substr(colon + 1));
	if (!isHeaderValueValid(value)) {
		fail(400);
		return;
	}

	if (lowerName == "host") {
		++_hostCount;
		if (_hostCount > 1 || !isValidHost(value)) {
			fail(400);
			return;
		}
		_request.setHeader("host", value);
	} else if (lowerName == "content-length") {
		if (_sawContentLength) {
			fail(400);
			return;
		}
		_sawContentLength = true;
		std::size_t parsedLen = 0;
		if (!parseDecimalSize(value, parsedLen)) {
			fail(400);
			return;
		}
		_request.setContentLength(parsedLen);
		_request.setHeader("content-length", value);
	} else if (lowerName == "transfer-encoding") {
		_sawTransferEncoding = true;
		_request.appendHeader("transfer-encoding", value, ", ");
	} else if (lowerName == "cookie") {
		_request.appendHeader("cookie", value, "; ");
	} else {
		_request.appendHeader(lowerName, value, ", ");
	}
}

void HttpParser::finalizeHeaders() {
	_headersComplete = true;

	if (_request.getVersion() == "HTTP/1.1" && _hostCount != 1) {
		fail(400);
		return;
	}
	if (_sawTransferEncoding && _sawContentLength) {
		fail(400);
		return;
	}
	if (_sawTransferEncoding) {
		if (_request.getVersion() == "HTTP/1.0") {
			fail(400);
			return;
		}
		const std::string te = _request.getHeader("transfer-encoding");
		std::size_t codingCount = 0;
		std::size_t chunkedCount = 0;
		std::size_t start = 0;
		while (start <= te.size()) {
			std::size_t comma = te.find(',', start);
			if (comma == std::string::npos) comma = te.size();
			const std::string token = Utils::toLower(
			    Utils::trimWhitespace(te.substr(start, comma - start)));
			if (!token.empty()) {
				++codingCount;
				if (token != "chunked") {
					fail(501);
					return;
				}
				++chunkedCount;
				if (chunkedCount > 1) {
					fail(400);
					return;
				}
			}
			if (comma == te.size()) break;
			start = comma + 1;
		}
		if (codingCount == 0) {
			fail(400);
			return;
		}
		_request.setChunked(true);
	}

	bool keepAlive = (_request.getVersion() == "HTTP/1.1");
	if (_request.hasHeader("connection")) {
		const std::string conn = _request.getHeader("connection");
		std::size_t start = 0;
		while (start <= conn.size()) {
			std::size_t comma = conn.find(',', start);
			if (comma == std::string::npos) comma = conn.size();
			const std::string token = Utils::toLower(
			    Utils::trimWhitespace(conn.substr(start, comma - start)));
			if (token == "close") {
				keepAlive = false;
				break;
			}
			if (_request.getVersion() == "HTTP/1.0" && token == "keep-alive") {
				keepAlive = true;
			}
			if (comma == conn.size()) break;
			start = comma + 1;
		}
	}
	_request.setKeepAlive(keepAlive);

	if (_request.isChunked()) {
		_state = STATE_CHUNKED;
		_chunkState = CHUNK_SIZE;
		_chunkCrlfStep = 0;
	} else if (_request.hasContentLength() && _request.getContentLength() > 0) {
		_bodyRemaining = _request.getContentLength();
		_state = STATE_BODY;
	} else {
		_state = STATE_COMPLETE;
		return;
	}

	if (_pauseAfterHeaders) {
		_paused = true;
	} else {
		checkBodySizeLimit();
	}
}

void HttpParser::checkBodySizeLimit() {
	if (_state == STATE_BODY && _maxBodySize > 0 &&
	    _request.getContentLength() > _maxBodySize) {
		fail(413);
	}
}

void HttpParser::parseBody(const char* data, std::size_t len,
                           std::size_t& pos) {
	const std::size_t avail = len - pos;
	const std::size_t toCopy =
	    (avail < _bodyRemaining) ? avail : _bodyRemaining;
	_request.appendBody(data + pos, toCopy);
	pos += toCopy;
	_bodyRemaining -= toCopy;
	if (_bodyRemaining == 0) _state = STATE_COMPLETE;
}

void HttpParser::parseChunked(const char* data, std::size_t len,
                              std::size_t& pos) {
	if (_chunkState == CHUNK_SIZE) {
		std::string line;
		if (!readLine(data, len, pos, MAX_CHUNK_LINE_LEN, false, line)) {
			return;
		}
		parseChunkSizeLine(line);
	} else if (_chunkState == CHUNK_DATA) {
		const std::size_t avail = len - pos;
		const std::size_t toCopy =
		    (avail < _chunkRemaining) ? avail : _chunkRemaining;
		_request.appendBody(data + pos, toCopy);
		pos += toCopy;
		_chunkRemaining -= toCopy;
		if (_chunkRemaining == 0) {
			_chunkState = CHUNK_DATA_CRLF;
			_chunkCrlfStep = 0;
		}
	} else if (_chunkState == CHUNK_DATA_CRLF) {
		while (pos < len && _chunkState == CHUNK_DATA_CRLF) {
			const char c = data[pos++];
			if (_chunkCrlfStep == 0) {
				if (c != '\r') {
					fail(400);
					return;
				}
				_chunkCrlfStep = 1;
			} else {
				if (c != '\n') {
					fail(400);
					return;
				}
				_chunkCrlfStep = 0;
				_chunkState = CHUNK_SIZE;
			}
		}
	} else if (_chunkState == CHUNK_TRAILERS) {
		std::string line;
		if (!readLine(data, len, pos, MAX_HEADER_LINE_LEN, false, line)) {
			return;
		}
		if (line.empty()) {
			_state = STATE_COMPLETE;
		} else {
			parseTrailerLine(line);
		}
	}
}

void HttpParser::parseChunkSizeLine(const std::string& line) {
	std::string sizePart;
	const std::size_t extPos = line.find(';');
	if (extPos != std::string::npos) {
		if (!isHeaderValueValid(line.substr(extPos + 1))) {
			fail(400);
			return;
		}
		sizePart = trimTrailingOws(line.substr(0, extPos));
	} else {
		sizePart = line;
	}

	std::size_t chunkSize = 0;
	if (!parseHexSize(sizePart, chunkSize)) {
		fail(400);
		return;
	}
	if (chunkSize == 0) {
		_chunkState = CHUNK_TRAILERS;
		return;
	}
	if (_maxBodySize > 0 &&
	    (chunkSize > _maxBodySize ||
	     _request.getBody().size() > _maxBodySize - chunkSize)) {
		fail(413);
		return;
	}
	_chunkRemaining = chunkSize;
	_chunkState = CHUNK_DATA;
}

void HttpParser::parseTrailerLine(const std::string& line) {
	_totalHeaderBytes += line.size() + 2;
	++_headerCount;
	if (_totalHeaderBytes > MAX_HEADER_BYTES ||
	    _headerCount > MAX_HEADER_COUNT) {
		fail(431);
		return;
	}
	if (line[0] == ' ' || line[0] == '\t') {
		fail(400);
		return;
	}
	const std::size_t colon = line.find(':');
	if (colon == std::string::npos || colon == 0) {
		fail(400);
		return;
	}
	if (!isToken(line.substr(0, colon))) {
		fail(400);
		return;
	}
	const std::string value = Utils::trimWhitespace(line.substr(colon + 1));
	if (!isHeaderValueValid(value)) {
		fail(400);
		return;
	}
}

void HttpParser::fail(int statusCode) {
	_state = STATE_ERROR;
	_errorCode = statusCode;
	_paused = false;
	_request.setKeepAlive(false);
}
