#ifndef HTTPRESPONSE_HPP
#define HTTPRESPONSE_HPP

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

	void setHeader(const std::string& name, const std::string& value);
	void addHeader(const std::string& name, const std::string& value);
	void removeHeader(const std::string& name);
	bool hasHeader(const std::string& name) const;
	std::string getHeader(const std::string& name) const;
	std::vector<std::string> getHeaders(const std::string& name) const;

	// A HEAD response carries the GET Content-Length but no body on the wire.
	std::string serialize(bool head = false) const;
	static std::string reason(int status);
};

#endif
