#ifndef PARSER_HPP
#define PARSER_HPP

#include "config/ServerConfig.hpp"
#include "parser/Token.hpp"
#include <cstddef>
#include <set>
#include <string>
#include <vector>

class Parser {
public:
	static std::vector<ServerConfig> parse(const std::string& text);

private:
	struct Directive {
		std::string name;
		std::vector<std::string> args;
		size_t line;
		size_t column;

		explicit Directive(const Token&);
	};

	struct ServerDirectives {
		std::set<std::string> configured;
		std::string listenHost;
		std::string host;
	};

	struct LocationDraft {
		LocationConfig config;
		std::set<std::string> configured;

		explicit LocationDraft(const std::string&);
	};

	std::vector<Token> _tokens;
	size_t _position;

	explicit Parser(const std::string&);
	bool isNext(Token::Kind) const;
	bool isKeyword(const std::string&) const;
	void expect(Token::Kind, const std::string&);
	Directive readDirective();

	std::vector<ServerConfig> parseServers();
	ServerConfig parseServer();
	void parseServerDirective(ServerConfig&, ServerDirectives&);
	void parseListen(const Directive&, ServerConfig&, std::string&);
	void parseServerName(const Directive&, ServerConfig&);
	void parseErrorPage(const Directive&, ServerConfig&);

	LocationDraft parseLocation();
	void parseLocationDirective(LocationConfig&, std::set<std::string>&);
	void parseAllowMethods(const Directive&, LocationConfig&);
	void parseAutoindex(const Directive&, LocationConfig&);
	void parseReturn(const Directive&, LocationConfig&);
	void parseUploadEnable(const Directive&, LocationConfig&);
	void parseUploadStore(const Directive&, LocationConfig&);
	void parseCgiExt(const Directive&, LocationConfig&);

	static size_t parseClientMaxBodySize(const Directive&);
	static std::string normalizeHost(const std::string&);

	static void finalizeLocation(LocationDraft&, const ServerConfig&);
	static void checkSingle(const std::string&, std::set<std::string>&);

	static bool isValidPort(int);
	static bool isValidMethod(const std::string&);
	static bool isValidErrorCode(int);
	static bool isValidRedirectCode(int);

	static void requireArgs(const Directive&, size_t min, size_t max);
};

#endif
