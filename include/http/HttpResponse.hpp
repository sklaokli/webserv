#ifndef HTTPRESPONSE_HPP
#define HTTPRESPONSE_HPP

#include <ctime>
#include <string>
#include <utility>
#include <vector>

struct HttpResponse {
	typedef std::pair<std::string, std::string> Header;
	typedef std::vector<Header> HeaderList;

	int status;
	HeaderList headers;
	std::string body;

	HttpResponse(int code = 200);

	void setStatus(int code);
	void setHeader(const std::string& name, const std::string& value);
	void addHeader(const std::string& name, const std::string& value);
	void removeHeader(const std::string& name);
	bool hasHeader(const std::string& name) const;
	std::string getHeader(const std::string& name) const;
	std::vector<std::string> getHeaders(const std::string& name) const;
	void setBody(const std::string& data, const std::string& contentType = "");
	void setContentType(const std::string& contentType);
	void setConnection(bool keepAlive);

	// A HEAD response carries the GET Content-Length but no body on the wire.
	std::string serialize(bool head = false) const;
	static std::string reason(int status);
	static std::string formatHttpDate(std::time_t timestamp);
	static std::string defaultErrorHtml(int status);
	static HttpResponse makeError(int status, bool keepAlive = false);
};

#endif
