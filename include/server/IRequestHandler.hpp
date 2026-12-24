#ifndef IREQUESTHANDLER_HPP
#define IREQUESTHANDLER_HPP

#include <cstddef>

class Connection;

class IRequestHandler {
public:
	virtual ~IRequestHandler() {}
	virtual void onHeadersComplete(Connection& conn) = 0;
	virtual void onBodyChunk(Connection& conn, const char* data,
	                         std::size_t len) = 0;
	virtual void onBodyComplete(Connection& conn) = 0;
	virtual void onWriteReady(Connection& conn) = 0;
};

#endif
