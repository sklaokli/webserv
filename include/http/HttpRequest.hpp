#ifndef HTTPREQUEST_HPP
#define HTTPREQUEST_HPP

#include <cstddef>
#include <map>
#include <string>
#include <utility>
#include <vector>

class ServerConfig;

class HttpRequest {
public:
	typedef std::pair<std::string, std::string> Header;
	typedef std::vector<Header> HeaderList;
	typedef std::map<std::string, std::string> QueryMap;

	HttpRequest();

	void clear();

	const std::string& getMethod() const;
	const std::string& getRawTarget() const;
	const std::string& getPath() const;
	const std::string& getQuery() const;
	const QueryMap& getQueryParams() const;
	bool hasQueryParam(const std::string& key) const;
	std::string getQueryParam(const std::string& key) const;
	const std::string& getVersion() const;
	const HeaderList& getHeaders() const;
	bool hasHeader(const std::string& name) const;
	std::string getHeader(const std::string& name) const;
	std::string getHost() const;
	std::string getHostName() const;
	std::string getContentType() const;
	const std::string& getBody() const;
	bool isChunked() const;
	bool hasContentLength() const;
	std::size_t getContentLength() const;
	bool shouldKeepAlive() const;

	const ServerConfig*
	selectVirtualHost(const std::vector<const ServerConfig*>& vhosts) const;

	void setMethod(const std::string& method);
	void setRawTarget(const std::string& rawTarget);
	void setPath(const std::string& path);
	void setQuery(const std::string& query);
	void setQueryParam(const std::string& key, const std::string& value);
	void setVersion(const std::string& version);
	void setHeader(const std::string& name, const std::string& value);
	void appendHeader(const std::string& name, const std::string& value,
	                  const std::string& sep);
	void appendBody(const char* data, std::size_t len);
	void setChunked(bool chunked);
	void setContentLength(std::size_t length);
	void setKeepAlive(bool keepAlive);

private:
	std::string _method;
	std::string _rawTarget;
	std::string _path;
	std::string _query;
	QueryMap _queryParams;
	std::string _version;
	HeaderList _headers;
	std::string _body;
	bool _isChunked;
	bool _hasContentLength;
	std::size_t _contentLength;
	bool _keepAlive;
};

#endif
