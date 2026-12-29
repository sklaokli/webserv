#include "common/TestHarness.hpp"
#include "config/ServerConfig.hpp"
#include "http/HttpParser.hpp"
#include "http/HttpRequest.hpp"
#include "http/HttpResponse.hpp"
#include "utils/Logger.hpp"
#include "utils/Utils.hpp"
#include <cstddef>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using TestHarness::beginCase;
using TestHarness::checkBool;
using TestHarness::checkContains;
using TestHarness::checkInt;
using TestHarness::checkNotContains;
using TestHarness::checkStr;
using TestHarness::endCase;
using TestHarness::readBytes;

static int
parseExpectError(const std::string& raw,
                 std::size_t maxBody = HttpParser::DEFAULT_MAX_BODY_SIZE) {
	HttpParser parser(maxBody);
	(void)parser.feed(raw);
	return parser.hasError() ? parser.getErrorCode() : 0;
}

static std::string toHex(std::size_t n) {
	std::ostringstream oss;
	oss << std::hex << n;
	return oss.str();
}

static std::string makeChunk(const std::string& payload,
                             const std::string& ext = "") {
	return toHex(payload.size()) + ext + "\r\n" + payload + "\r\n";
}

static std::size_t feedInSteps(HttpParser& parser, const std::string& data,
                               std::size_t step) {
	std::size_t total = 0;
	while (total < data.size() && !parser.isComplete() && !parser.hasError()) {
		std::size_t n = data.size() - total;
		if (n > step) n = step;
		const std::size_t consumed = parser.feed(data.data() + total, n);
		total += consumed;
		if (consumed == 0) break;
	}
	return total;
}

static void testBasicRequests() {
	beginCase("basic_requests");
	const char* methods[] = {"GET", "POST", "DELETE", "HEAD", "PUT"};
	bool allMethodsOk = true;
	for (std::size_t i = 0; i < sizeof(methods) / sizeof(methods[0]); ++i) {
		HttpParser parser;
		const std::string raw = std::string(methods[i]) +
		                        " /item HTTP/1.1\r\n"
		                        "Host: localhost\r\n\r\n";
		const std::size_t consumed = parser.feed(raw);
		if (!parser.isComplete() || consumed != raw.size() ||
		    parser.getRequest().getMethod() != methods[i] ||
		    parser.getRequest().getVersion() != "HTTP/1.1" ||
		    !parser.getRequest().shouldKeepAlive()) {
			allMethodsOk = false;
		}
	}
	checkBool(allMethodsOk, true, "GET/POST/DELETE/HEAD/PUT 1.1");

	{
		HttpParser parser;
		const std::string fixture =
		    readBytes("tests/http/fixtures/requests/get_index.http");
		const std::size_t consumed = parser.feed(fixture);
		checkBool(parser.isComplete(), true, "fixture completes");
		checkInt(static_cast<int>(consumed), static_cast<int>(fixture.size()),
		         "fixture fully consumed");
		checkStr(parser.getRequest().getMethod(), "GET", "fixture method");
		checkStr(parser.getRequest().getPath(), "/index.html", "fixture path");
		checkStr(parser.getRequest().getHost(), "localhost", "fixture host");
		checkBool(parser.getRequest().shouldKeepAlive(), false,
		          "Connection: close disables KA");
	}

	{
		HttpParser parser;
		const std::string raw = "GET / HTTP/1.1\r\n"
		                        "hOsT:   Example.COM:8080  \t \r\n"
		                        "X-Custom: one\r\n"
		                        "x-custom: two\r\n"
		                        "Cookie: a=1\r\n"
		                        "cookie: b=2\r\n"
		                        "Accept-Language: en\r\n"
		                        "\r\n";
		(void)parser.feed(raw);
		checkBool(parser.isComplete(), true, "combined headers complete");
		checkStr(parser.getRequest().getHeader("HOST"), "Example.COM:8080",
		         "case-insensitive lookup + OWS trim");
		checkStr(parser.getRequest().getHeader("x-custom"), "one, two",
		         "repeatable header combines ', '");
		checkStr(parser.getRequest().getHeader("COOKIE"), "a=1; b=2",
		         "cookie header combines '; '");
	}

	{
		HttpParser p1;
		(void)p1.feed("GET / HTTP/1.0\r\n\r\n");
		checkBool(p1.isComplete() && !p1.getRequest().shouldKeepAlive(), true,
		          "HTTP/1.0 default close");

		HttpParser p2;
		(void)p2.feed("GET / HTTP/1.0\r\nConnection: keep-alive\r\n\r\n");
		checkBool(p2.isComplete() && p2.getRequest().shouldKeepAlive(), true,
		          "HTTP/1.0 explicit keep-alive");

		HttpParser p3;
		(void)p3.feed("GET / HTTP/1.1\r\nHost: x\r\n"
		              "Connection: keep-alive, close\r\n\r\n");
		checkBool(p3.isComplete() && !p3.getRequest().shouldKeepAlive(), true,
		          "Connection close wins");
	}
	endCase();
}

static void testPartialStreaming() {
	beginCase("partial_streaming");
	const std::string req1 = "POST /upload HTTP/1.1\r\n"
	                         "Host: localhost\r\n"
	                         "Content-Length: 5\r\n"
	                         "\r\n"
	                         "hello";
	const std::string req2 = "POST /chunked HTTP/1.1\r\n"
	                         "Host: localhost\r\n"
	                         "Transfer-Encoding: chunked\r\n"
	                         "\r\n"
	                         "3\r\nabc\r\n4\r\ndefg\r\n0\r\n\r\n";
	const std::string stream = req1 + req2 + "GET /tail HTTP/1.1\r\n";

	HttpParser parser;
	const std::size_t n1 = feedInSteps(parser, stream, 1);
	checkBool(parser.isComplete(), true, "req1 1-byte complete");
	checkInt(static_cast<int>(n1), static_cast<int>(req1.size()),
	         "req1 exact bytes consumed");
	checkStr(parser.getRequest().getBody(), "hello", "req1 body");

	parser.reset();
	checkInt(parser.getState(), HttpParser::STATE_REQUEST_LINE,
	         "reset returns REQUEST_LINE");
	const std::string rest = stream.substr(n1);
	const std::size_t n2 = feedInSteps(parser, rest, 1);
	checkBool(parser.isComplete(), true, "req2 1-byte complete");
	checkInt(static_cast<int>(n2), static_cast<int>(req2.size()),
	         "req2 exact bytes consumed");
	checkStr(parser.getRequest().getBody(), "abcdefg", "req2 chunked body");
	checkBool(parser.getRequest().isChunked(), true, "req2 isChunked");
	checkStr(rest.substr(n2), "GET /tail HTTP/1.1\r\n",
	         "pipelined tail preserved");

	{
		HttpParser p;
		const std::string both = req1 + req2;
		const std::size_t c1 = p.feed(both);
		checkInt(static_cast<int>(c1), static_cast<int>(req1.size()),
		         "single-buffer pipeline stops at req1");
		p.reset();
		const std::size_t c2 = p.feed(both.data() + c1, both.size() - c1);
		checkInt(static_cast<int>(c2), static_cast<int>(req2.size()),
		         "single-buffer pipeline completes req2");
		checkStr(p.getRequest().getBody(), "abcdefg",
		         "pipeline req2 body intact");
	}
	endCase();
}

static void testUrlQueryAndVhost() {
	beginCase("url_query_and_vhost");
	{
		HttpParser parser;
		const std::string rawTarget =
		    "/dir/caf%C3%A9%20bar?key=val%201&flag&empty=&a=b=c&&k%3D1=v%262";
		const std::string raw =
		    "GET " + rawTarget + " HTTP/1.1\r\nHost: MySite.LOCAL:8080\r\n\r\n";
		(void)parser.feed(raw);
		checkBool(parser.isComplete(), true, "encoded target complete");
		checkStr(parser.getRequest().getRawTarget(), rawTarget,
		         "rawTarget preserved unmodified");
		checkStr(parser.getRequest().getPath(), "/dir/caf\xC3\xA9 bar",
		         "path decoded incl UTF-8");
		checkStr(parser.getRequest().getQuery(),
		         "key=val%201&flag&empty=&a=b=c&&k%3D1=v%262",
		         "raw query preserved");
		checkStr(parser.getRequest().getQueryParam("key"), "val 1",
		         "query key decoded");
		checkBool(parser.getRequest().hasQueryParam("flag"), true,
		          "query flag present");
		checkStr(parser.getRequest().getQueryParam("flag"), "",
		         "query flag empty val");
		checkStr(parser.getRequest().getQueryParam("empty"), "",
		         "query empty value");
		checkStr(parser.getRequest().getQueryParam("a"), "b=c",
		         "query value keeps '='");
		checkStr(parser.getRequest().getQueryParam("k=1"), "v&2",
		         "query key/val decoded");
		checkStr(parser.getRequest().getHostName(), "mysite.local",
		         "getHostName lowercased sans port");
	}

	{
		HttpParser parser;
		(void)parser.feed(
		    "GET /a/../secret HTTP/1.1\r\nHost: [::1]:8080\r\n\r\n");
		checkBool(parser.isComplete(), true, ".. left to PathResolver");
		checkStr(parser.getRequest().getRawTarget(), "/a/../secret",
		         ".. rawTarget intact");
		checkStr(parser.getRequest().getHostName(), "[::1]",
		         "IPv6 getHostName sans port");
	}

	const char* badTargets[] = {"http://example.com/",
	                            "relative",
	                            "/bad%",
	                            "/bad%zz",
	                            "/%00",
	                            "/a?x=%0d",
	                            "/a#frag",
	                            "/back\\slash",
	                            "/raw\xC3\xA9"};
	bool allBadTarget400 = true;
	for (std::size_t i = 0; i < sizeof(badTargets) / sizeof(badTargets[0]);
	     ++i) {
		const std::string raw = std::string("GET ") + badTargets[i] +
		                        " HTTP/1.1\r\nHost: localhost\r\n\r\n";
		if (parseExpectError(raw) != 400) allBadTarget400 = false;
	}
	checkBool(allBadTarget400, true, "malformed targets return 400");

	const std::string maxUri(HttpParser::MAX_URI_LEN - 1, 'a');
	{
		HttpParser p;
		(void)p.feed("GET /" + maxUri + " HTTP/1.1\r\nHost: localhost\r\n\r\n");
		checkBool(p.isComplete(), true, "exact MAX_URI_LEN accepted");
	}
	checkInt(parseExpectError("GET /" + maxUri +
	                          "x HTTP/1.1\r\nHost: localhost\r\n\r\n"),
	         414, "MAX_URI_LEN + 1 returns 414");

	ServerConfig def;
	def.setDefault(true);
	def.addServerName("default.local");
	ServerConfig alt;
	alt.addServerName("Api.Local");
	std::vector<const ServerConfig*> vhosts;
	vhosts.push_back(&def);
	vhosts.push_back(&alt);

	HttpParser vp1;
	(void)vp1.feed("GET / HTTP/1.1\r\nHost: api.local:8080\r\n\r\n");
	checkBool(vp1.getRequest().selectVirtualHost(vhosts) == &alt, true,
	          "vhost matches server_name case-insensitive");

	HttpParser vp2;
	(void)vp2.feed("GET / HTTP/1.1\r\nHost: unknown.local\r\n\r\n");
	checkBool(vp2.getRequest().selectVirtualHost(vhosts) == &def, true,
	          "vhost falls back to default");
	endCase();
}

static void testRfc7230Validation() {
	beginCase("rfc7230_validation");
	checkInt(parseExpectError("GET / HTTP/1.1\r\n\r\n"), 400,
	         "HTTP/1.1 missing Host -> 400");
	checkInt(parseExpectError("GET / HTTP/1.1\r\nHost: a\r\nHost: b\r\n\r\n"),
	         400, "duplicate Host -> 400");
	checkInt(parseExpectError("GET / HTTP/1.1\r\nHost: \r\n\r\n"), 400,
	         "empty Host -> 400");
	checkInt(parseExpectError("GET / HTTP/1.1\r\nHost: localhost:0\r\n\r\n"),
	         400, "Host port 0 -> 400");
	checkInt(
	    parseExpectError("GET / HTTP/1.1\r\nHost: localhost:99999\r\n\r\n"),
	    400, "Host port > 65535 -> 400");
	checkInt(parseExpectError("GET / HTTP/1.1\r\nHost: bad host\r\n\r\n"), 400,
	         "Host whitespace -> 400");
	checkInt(parseExpectError("GET / HTTP/1.1\r\nHost: user@host\r\n\r\n"), 400,
	         "Host '@' -> 400");
	checkInt(parseExpectError("GET / HTTP/1.1\r\nHost: localhost:\r\n\r\n"),
	         400, "Host empty port -> 400");

	checkInt(parseExpectError("GET  / HTTP/1.1\r\nHost: x\r\n\r\n"), 400,
	         "double space request line -> 400");
	checkInt(parseExpectError("GET / HTTP/1.1\nHost: x\n\n"), 400,
	         "bare LF -> 400");
	checkInt(parseExpectError("GET / HTTP/1.1\r\nHost: a\rb\r\n\r\n"), 400,
	         "bare CR in header -> 400");
	checkInt(parseExpectError(
	             std::string("GET / HTTP/1.1\r\nHost: a\0b\r\n\r\n", 30)),
	         400, "embedded NUL in header -> 400");
	checkInt(parseExpectError("GET/ / HTTP/1.1\r\nHost: x\r\n\r\n"), 400,
	         "malformed method token -> 400");
	checkInt(parseExpectError("PATCH / HTTP/1.1\r\nHost: x\r\n\r\n"), 501,
	         "unsupported method PATCH -> 501");
	checkInt(parseExpectError("OPTIONS / HTTP/1.1\r\nHost: x\r\n\r\n"), 501,
	         "unsupported method OPTIONS -> 501");
	checkInt(parseExpectError(
	             std::string(HttpParser::MAX_REQUEST_LINE_LEN + 10, 'A') +
	             " / HTTP/1.1\r\n"),
	         501, "oversized method token -> 501");
	checkInt(
	    parseExpectError("GET / HTTP/1.1" + std::string(9000, 'x') + "\r\n"),
	    400, "oversized HTTP version -> 400");
	{
		HttpParser p;
		const std::string raw =
		    "GET / HTTP/1.1" + std::string(9000, 'x') + "\r\n";
		(void)feedInSteps(p, raw, 1);
		checkBool(p.hasError() && p.getErrorCode() == 400, true,
		          "streamed oversized version -> 400");
	}
	checkInt(parseExpectError("GET /" +
	                          std::string(HttpParser::MAX_URI_LEN - 1, 'a') +
	                          " HTTP/1.1" + std::string(100, 'x') + "\r\n"),
	         400, "MAX_URI_LEN + huge version -> 400");
	checkInt(parseExpectError("GET /" +
	                          std::string(HttpParser::MAX_URI_LEN + 59, 'a') +
	                          " HTTP/1.1\r\n"),
	         414, "oversized URI before 2nd SP -> 414");
	checkInt(parseExpectError(" /" + std::string(9000, 'a') + "\r\n"), 400,
	         "leading space overflow -> 400");
	checkInt(parseExpectError("GET  /" + std::string(9000, 'a') + "\r\n"), 400,
	         "double space overflow -> 400");
	checkInt(parseExpectError("G@T /" + std::string(9000, 'a') + "\r\n"), 400,
	         "invalid method + huge target -> 400");
	checkInt(parseExpectError("PATCH /" + std::string(9000, 'a') + "\r\n"), 501,
	         "unsupported method + huge target -> 501");
	checkInt(parseExpectError("GET / HTTP/2.0\r\nHost: x\r\n\r\n"), 505,
	         "HTTP/2.0 -> 505");
	checkInt(parseExpectError("GET / HTTP/0.9\r\nHost: x\r\n\r\n"), 505,
	         "HTTP/0.9 -> 505");
	checkInt(parseExpectError("GET / HTTP/1.x\r\nHost: x\r\n\r\n"), 400,
	         "malformed version -> 400");

	checkInt(parseExpectError("GET / HTTP/1.1\r\nHost : x\r\n\r\n"), 400,
	         "space before colon -> 400");
	checkInt(parseExpectError("GET / HTTP/1.1\r\nHost: x\r\n folded\r\n\r\n"),
	         400, "obs-fold rejected -> 400");
	checkInt(parseExpectError("GET / HTTP/1.1\r\nHost: x\r\n"
	                          "Transfer-Encoding: chunked\r\n"
	                          "Content-Length: 0\r\n\r\n"),
	         400, "TE + CL smuggling -> 400");
	checkInt(parseExpectError("GET / HTTP/1.1\r\nHost: x\r\n"
	                          "Content-Length: 1\r\n"
	                          "Content-Length: 1\r\n\r\n"),
	         400, "duplicate Content-Length -> 400");
	checkInt(parseExpectError("GET / HTTP/1.1\r\nHost: x\r\n"
	                          "Content-Length: 12a\r\n\r\n"),
	         400, "non-numeric Content-Length -> 400");
	checkInt(parseExpectError("POST / HTTP/1.0\r\n"
	                          "Transfer-Encoding: chunked\r\n\r\n"),
	         400, "TE on HTTP/1.0 -> 400");
	checkInt(parseExpectError("POST / HTTP/1.1\r\nHost: x\r\n"
	                          "Transfer-Encoding: chunked, chunked\r\n\r\n"),
	         400, "duplicate chunked -> 400");
	checkInt(parseExpectError("POST / HTTP/1.1\r\nHost: x\r\n"
	                          "Transfer-Encoding: gzip\r\n\r\n"),
	         501, "unsupported TE gzip -> 501");

	{
		std::string many = "GET / HTTP/1.1\r\nHost: x\r\n";
		for (int i = 0; i < HttpParser::MAX_HEADER_COUNT; ++i) {
			many += "X-H-" + Utils::toString(i) + ": 1\r\n";
		}
		many += "\r\n";
		checkInt(parseExpectError(many), 431, "too many headers -> 431");
	}
	{
		const std::string huge =
		    "GET / HTTP/1.1\r\nHost: x\r\nX-Big: " +
		    std::string(HttpParser::MAX_HEADER_LINE_LEN + 10, 'a') + "\r\n\r\n";
		checkInt(parseExpectError(huge), 431, "oversized header line -> 431");
	}
	{
		HttpParser p;
		(void)p.feed("GET / HTTP/1.1\r\nHost: x\r\n"
		             "Connection: keep-alive\r\n"
		             "Transfer-Encoding: gzip\r\n\r\n");
		checkBool(p.hasError() && !p.getRequest().shouldKeepAlive(), true,
		          "error disables keep-alive");
	}
	endCase();
}

static void testContentLengthAndLimits() {
	beginCase("content_length_and_limits");
	const std::string binPayload("\x00\x01\x02\xff\xfe\r\n\x00", 8);
	{
		HttpParser parser(8);
		const std::string raw = "POST /bin HTTP/1.1\r\n"
		                        "Host: localhost\r\n"
		                        "Content-Length: 8\r\n"
		                        "\r\n" +
		                        binPayload;
		(void)parser.feed(raw);
		checkBool(parser.isComplete(), true, "exact maxBodySize accepted");
		checkBool(parser.getRequest().getBody() == binPayload, true,
		          "binary body with NUL intact");
	}

	{
		HttpParser parser(8);
		const std::string raw = "POST /bin HTTP/1.1\r\n"
		                        "Host: localhost\r\n"
		                        "Content-Length: 9\r\n\r\n";
		(void)parser.feed(raw);
		checkBool(parser.hasError(), true, "limit + 1 fails before body");
		checkInt(parser.getErrorCode(), 413, "limit + 1 returns 413");
	}

	{
		HttpParser parser(0);
		const std::string big(4096, 'Z');
		(void)parser.feed("POST /u HTTP/1.1\r\nHost: x\r\n"
		                  "Content-Length: 4096\r\n\r\n" +
		                  big);
		checkBool(parser.isComplete() && parser.getRequest().getBody() == big,
		          true, "maxBodySize 0 unlimited");
	}

	{
		HttpParser parser(100);
		parser.setPauseAfterHeaders(true);
		const std::string headers = "POST /small HTTP/1.1\r\nHost: x\r\n"
		                            "Content-Length: 10\r\n\r\n";
		const std::string body = "0123456789";
		const std::string full = headers + body;
		const std::size_t n1 = parser.feed(full);
		checkBool(parser.isPaused(), true, "pauses after headers with body");
		checkInt(static_cast<int>(n1), static_cast<int>(headers.size()),
		         "stops at header boundary");
		parser.setMaxBodySize(5);
		const std::size_t n2 = parser.feed(full.data() + n1, full.size() - n1);
		checkInt(static_cast<int>(n2), 0, "no body consumed on 413");
		checkInt(parser.getErrorCode(), 413, "dynamic limit rejects with 413");
	}

	{
		HttpParser parser(100);
		parser.setPauseAfterHeaders(true);
		const std::string headersOnly = "POST /small HTTP/1.1\r\nHost: x\r\n"
		                                "Content-Length: 10\r\n\r\n";
		(void)parser.feed(headersOnly);
		checkBool(parser.isPaused(), true, "pauses on headers-only recv");
		parser.setMaxBodySize(5);
		(void)parser.feed(NULL, 0);
		checkInt(parser.getErrorCode(), 413,
		         "feed(NULL,0) triggers deferred 413");
	}
	endCase();
}

static void testChunkedDecoding() {
	beginCase("chunked_decoding");
	{
		HttpParser parser;
		const std::string binPart("\x00\r\n\xff\x00", 5);
		const std::string raw = "POST /up HTTP/1.1\r\n"
		                        "Host: localhost\r\n"
		                        "Transfer-Encoding: chunked\r\n"
		                        "\r\n"
		                        "000A ;ext=1\r\n0123456789\r\n" +
		                        makeChunk(binPart, ";k=v") +
		                        "0000\r\nX-Trailer: value\r\n\r\n";
		const std::size_t consumed = feedInSteps(parser, raw, 7);
		checkBool(parser.isComplete(), true, "chunked with ext & trailer ok");
		checkInt(static_cast<int>(consumed), static_cast<int>(raw.size()),
		         "chunked fully consumed");
		checkStr(parser.getRequest().getBody(), "0123456789" + binPart,
		         "chunked binary body exact");
	}

	{
		std::string expected;
		std::string wire = "POST /large HTTP/1.1\r\nHost: localhost\r\n"
		                   "Transfer-Encoding: chunked\r\n\r\n";
		for (std::size_t i = 0; i < 64; ++i) {
			const std::string piece(4200, static_cast<char>('A' + (i % 26)));
			expected += piece;
			wire += makeChunk(piece);
		}
		wire += "0\r\n\r\n";
		HttpParser parser(300000);
		(void)feedInSteps(parser, wire, 137);
		checkBool(parser.isComplete(), true, "large >256KiB chunked complete");
		checkBool(parser.getRequest().getBody() == expected, true,
		          "large chunked body byte-exact");
	}

	{
		const std::string wire = "POST /big HTTP/1.1\r\nHost: x\r\n"
		                         "Transfer-Encoding: chunked\r\n\r\n" +
		                         makeChunk("12345") + makeChunk("67890") +
		                         "0\r\n\r\n";
		checkInt(parseExpectError(wire, 9), 413, "chunked mid-stream 413");
	}

	checkInt(parseExpectError("POST / HTTP/1.1\r\nHost: x\r\n"
	                          "Transfer-Encoding: chunked\r\n\r\n"
	                          "4 \r\nabcd\r\n0\r\n\r\n"),
	         400, "trailing space without ';' -> 400");
	checkInt(parseExpectError("POST / HTTP/1.1\r\nHost: x\r\n"
	                          "Transfer-Encoding: chunked\r\n\r\n"
	                          " 4\r\nabcd\r\n0\r\n\r\n"),
	         400, "leading space chunk size -> 400");
	checkInt(parseExpectError("POST / HTTP/1.1\r\nHost: x\r\n"
	                          "Transfer-Encoding: chunked\r\n\r\n"
	                          "xyz\r\n\r\n"),
	         400, "non-hex chunk size -> 400");
	checkInt(parseExpectError("POST / HTTP/1.1\r\nHost: x\r\n"
	                          "Transfer-Encoding: chunked\r\n\r\n"
	                          "3\r\nabcXX"),
	         400, "bad chunk CRLF -> 400");
	checkInt(parseExpectError("POST / HTTP/1.1\r\nHost: x\r\n"
	                          "Transfer-Encoding: chunked\r\n\r\n"
	                          "0\r\nBad Trailer\r\n\r\n"),
	         400, "malformed trailer -> 400");
	{
		std::string wire = "POST / HTTP/1.1\r\nHost: x\r\n"
		                   "Transfer-Encoding: chunked\r\n\r\n0\r\n";
		for (int i = 0; i < HttpParser::MAX_HEADER_COUNT; ++i) {
			wire += "X-T-" + Utils::toString(i) + ": 1\r\n";
		}
		wire += "\r\n";
		checkInt(parseExpectError(wire), 431, "trailer count limit -> 431");
	}
	endCase();
}

static void testHttpResponseBuilder() {
	beginCase("http_response_builder");
	checkStr(HttpResponse::reason(431), "Request Header Fields Too Large",
	         "reason 431");
	checkStr(HttpResponse::reason(505), "HTTP Version Not Supported",
	         "reason 505");
	checkStr(HttpResponse::formatHttpDate(0), "Thu, 01 Jan 1970 00:00:00 GMT",
	         "RFC 7231 epoch date");

	HttpResponse res;
	res.setStatus(201);
	res.setBody("created", "text/plain");
	const std::string wire = res.serialize();
	checkContains(wire, "HTTP/1.1 201 Created\r\n", "201 status line");
	checkContains(wire, "Server: webserv/1.0\r\n", "default Server header");
	checkContains(wire, "Date: ", "default Date header");
	checkContains(wire, "Content-Type: text/plain\r\n", "Content-Type set");
	checkContains(wire, "Content-Length: 7\r\n", "exact Content-Length");
	checkNotContains(wire, "Connection:", "does not invent Connection");
	checkContains(wire, "\r\n\r\ncreated", "body serialized");

	HttpResponse custom(200);
	custom.setHeader("server", "custom-srv");
	custom.setHeader("date", "Thu, 01 Jan 1970 00:00:00 GMT");
	custom.setConnection(true);
	custom.setBody("ok", "text/plain");
	const std::string customWire = custom.serialize();
	checkNotContains(customWire, "Server: webserv/1.0", "no duplicate Server");
	checkContains(customWire, "server: custom-srv\r\n", "keeps custom Server");
	checkContains(customWire, "Connection: keep-alive\r\n",
	              "explicit keep-alive");

	const std::string headWire = custom.serialize(true);
	checkContains(headWire, "Content-Length: 2\r\n", "HEAD keeps CL");
	checkBool(headWire.find("\r\n\r\n") + 4 == headWire.size(), true,
	          "HEAD omits body");

	HttpResponse r204(204);
	r204.setBody("ignored");
	const std::string wire204 = r204.serialize();
	checkNotContains(wire204, "Content-Length", "204 omits CL");
	checkNotContains(wire204, "ignored", "204 omits body");

	HttpResponse err = HttpResponse::makeError(400);
	const std::string errWire = err.serialize();
	checkContains(errWire, "HTTP/1.1 400 Bad Request\r\n", "makeError 400");
	checkContains(errWire, "Connection: close\r\n", "makeError closes");
	checkContains(errWire, "<h1>400 Bad Request</h1>", "default error HTML");

	bool threw = false;
	try {
		HttpResponse bad(200);
		bad.setHeader("X-Bad", "a\r\nInjected: 1");
		(void)bad.serialize();
	} catch (const std::runtime_error&) {
		threw = true;
	}
	checkBool(threw, true, "header injection throws");
	endCase();
}

int main(int argc, char** argv) {
	if (!TestHarness::parseArgs(argc, argv)) return 2;

	Logger::setLogLevel(Logger::ERROR);
	TestHarness::beginSuite("webserv parser", 26, 30);
	try {
		testBasicRequests();
		testPartialStreaming();
		testUrlQueryAndVhost();
		testRfc7230Validation();
		testContentLengthAndLimits();
		testChunkedDecoding();
		testHttpResponseBuilder();
	} catch (const std::exception& e) {
		std::cerr << "Test harness error: " << e.what() << "\n";
		return 1;
	}
	return TestHarness::finishSuite();
}
