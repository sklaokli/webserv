#include "parser/Parser.hpp"
#include "parser/Lexer.hpp"
#include "utils/Utils.hpp"
#include <stdexcept>

Parser::Directive::Directive(const Token& token)
    : name(token.value), args(), line(token.line), column(token.column) {}

Parser::LocationDraft::LocationDraft(const std::string& path)
    : config(path), configured() {}

Parser::Parser(const std::string& text)
    : _tokens(Lexer::tokenize(text)), _position(0) {}

static std::runtime_error parseError(
    size_t line, size_t column, const std::string& message) {
	return std::runtime_error("Configuration error at " + Utils::toString(line) +
	                          ":" + Utils::toString(column) + ": " + message);
}

std::vector<ServerConfig> Parser::parse(const std::string& text) {
	Parser parser(text);
	return parser.parseServers();
}

bool Parser::isNext(Token::Kind kind) const {
	return _position < _tokens.size() && _tokens[_position].kind == kind;
}

bool Parser::isKeyword(const std::string& word) const {
	return isNext(Token::WORD) && _tokens[_position].value == word;
}

void Parser::expect(Token::Kind kind, const std::string& expected) {
	if (_position == _tokens.size()) {
		const std::string message =
		    "Reached end of file while expecting '" + expected + "'";
		if (!_tokens.empty()) {
			const Token& last = _tokens.back();
			throw parseError(last.line, last.column, message);
		}
		throw std::runtime_error(message);
	}
	const Token& token = _tokens[_position];
	if (token.kind != kind || (kind == Token::WORD && token.value != expected)) {
		throw parseError(token.line, token.column,
		                 "Expected '" + expected + "', found '" + token.value + "'");
	}
	++_position;
}

Parser::Directive Parser::readDirective() {
	if (!isNext(Token::WORD)) {
		const Token& token = _tokens[_position];
		throw parseError(token.line, token.column, "Expected a directive name");
	}
	const Token& token = _tokens[_position++];
	Directive dir(token);
	while (isNext(Token::WORD) || isNext(Token::QUOTED)) {
		dir.args.push_back(_tokens[_position++].value);
	}
	expect(Token::SEMICOLON, ";");
	return dir;
}

std::vector<ServerConfig> Parser::parseServers() {
	std::vector<ServerConfig> servers;
	while (_position < _tokens.size()) {
		servers.push_back(parseServer());
	}
	return servers;
}

ServerConfig Parser::parseServer() {
	expect(Token::WORD, "server");
	expect(Token::OPEN_BRACE, "{");

	ServerConfig server;
	ServerDirectives directives;
	std::vector<LocationDraft> locations;
	while (_position < _tokens.size() && !isNext(Token::CLOSE_BRACE)) {
		if (isKeyword("location")) {
			locations.push_back(parseLocation());
		} else {
			parseServerDirective(server, directives);
		}
	}

	expect(Token::CLOSE_BRACE, "}");
	if (!directives.host.empty() && !directives.listenHost.empty() &&
	    directives.host != directives.listenHost) {
		const Token& end = _tokens[_position - 1];
		throw parseError(end.line, end.column,
		                 "Conflicting addresses in 'host' and 'listen'");
	}
	if (!directives.host.empty()) {
		server.setHost(directives.host);
	} else if (!directives.listenHost.empty()) {
		server.setHost(directives.listenHost);
	}

	for (size_t i = 0; i < locations.size(); ++i) {
		finalizeLocation(locations[i], server);
		server.addLocation(locations[i].config);
	}
	return server;
}

void Parser::checkSingle(
    const std::string& name, std::set<std::string>& configured) {
	if (!configured.insert(name).second) {
		throw std::runtime_error("Duplicate directive '" + name + "'");
	}
}

void Parser::parseServerDirective(
    ServerConfig& server, ServerDirectives& directives) {
	const Directive dir = readDirective();
	try {
		if (dir.name != "server_name" && dir.name != "error_page") {
			checkSingle(dir.name, directives.configured);
		}
		if (dir.name == "listen") {
			parseListen(dir, server, directives.listenHost);
		} else if (dir.name == "host") {
			requireArgs(dir, 1, 1);
			directives.host = normalizeHost(dir.args[0]);
		} else if (dir.name == "server_name") {
			parseServerName(dir, server);
		} else if (dir.name == "client_max_body_size") {
			server.setClientMaxBodySize(parseClientMaxBodySize(dir));
		} else if (dir.name == "root") {
			requireArgs(dir, 1, 1);
			server.setRoot(dir.args[0]);
		} else if (dir.name == "index") {
			requireArgs(dir, 1, 1);
			server.setIndex(dir.args[0]);
		} else if (dir.name == "error_page") {
			parseErrorPage(dir, server);
		} else {
			throw std::runtime_error("Unknown directive '" + dir.name +
			                         "'");
		}
	} catch (const std::runtime_error& error) {
		throw parseError(dir.line, dir.column, error.what());
	}
}

void Parser::parseListen(
    const Directive& dir, ServerConfig& server, std::string& host) {
	requireArgs(dir, 1, 1);
	const std::string& arg = dir.args[0];
	const size_t colon = arg.find(':');
	std::string portStr = arg;

	if (colon != std::string::npos) {
		host = colon == 0 ? "127.0.0.1" :
		                    normalizeHost(arg.substr(0, colon));
		portStr = arg.substr(colon + 1);
	}
	const int port = Utils::toInt(portStr);
	if (!isValidPort(port)) {
		throw std::runtime_error("Invalid port '" + portStr + "'");
	}
	server.setPort(port);
}

void Parser::parseServerName(const Directive& dir, ServerConfig& server) {
	requireArgs(dir, 1, 0);
	for (std::vector<std::string>::const_iterator it = dir.args.begin();
	     it != dir.args.end(); ++it) {
		if (it->empty()) {
			throw std::runtime_error("Empty server_name");
		}
		server.addServerName(*it);
	}
}

void Parser::parseErrorPage(const Directive& dir, ServerConfig& server) {
	requireArgs(dir, 2, 0);
	std::string uri = dir.args.back();
	for (std::vector<std::string>::const_iterator it = dir.args.begin();
	     it != dir.args.end() - 1; ++it) {
		int code = Utils::toInt(*it);
		if (!isValidErrorCode(code)) {
			throw std::runtime_error("Invalid HTTP error code '" + *it +
			                         "'");
		}
		server.addErrorPage(code, uri);
	}
}

Parser::LocationDraft Parser::parseLocation() {
	const Token& keyword = _tokens[_position];
	expect(Token::WORD, "location");
	if (!isNext(Token::WORD) && !isNext(Token::QUOTED)) {
		throw parseError(keyword.line, keyword.column, "Missing location path");
	}
	const Token& path = _tokens[_position++];
	if (path.value.empty() || path.value[0] != '/') {
		throw parseError(path.line, path.column, "Location path must start with '/'");
	}
	expect(Token::OPEN_BRACE, "{");

	LocationDraft location(path.value);
	while (_position < _tokens.size() && !isNext(Token::CLOSE_BRACE)) {
		parseLocationDirective(location.config, location.configured);
	}
	expect(Token::CLOSE_BRACE, "}");
	return location;
}

void Parser::parseLocationDirective(
    LocationConfig& loc, std::set<std::string>& configured) {
	const Directive dir = readDirective();
	try {
		if (dir.name != "cgi_ext") {
			checkSingle(dir.name, configured);
		}
		if (dir.name == "allow_methods") {
			parseAllowMethods(dir, loc);
		} else if (dir.name == "root" || dir.name == "alias") {
			requireArgs(dir, 1, 1);
			if (configured.count("root") && configured.count("alias")) {
				throw std::runtime_error("root and alias are mutually exclusive");
			}
			if (dir.name == "root") {
				loc.setRoot(dir.args[0]);
			} else {
				if (dir.args[0].empty()) {
					throw std::runtime_error("Empty alias");
				}
				loc.setAlias(dir.args[0]);
			}
		} else if (dir.name == "index") {
			requireArgs(dir, 1, 1);
			loc.setIndex(dir.args[0]);
		} else if (dir.name == "autoindex") {
			parseAutoindex(dir, loc);
		} else if (dir.name == "return") {
			parseReturn(dir, loc);
		} else if (dir.name == "client_max_body_size") {
			loc.setClientMaxBodySize(parseClientMaxBodySize(dir));
		} else if (dir.name == "upload_enable") {
			parseUploadEnable(dir, loc);
		} else if (dir.name == "upload_store") {
			parseUploadStore(dir, loc);
		} else if (dir.name == "cgi_ext") {
			parseCgiExt(dir, loc);
		} else {
			throw std::runtime_error("Unknown directive '" + dir.name +
			                         "' in location");
		}
	} catch (const std::runtime_error& error) {
		throw parseError(dir.line, dir.column, error.what());
	}
}

void Parser::parseAllowMethods(const Directive& dir, LocationConfig& loc) {
	requireArgs(dir, 1, 0);
	for (std::vector<std::string>::const_iterator it = dir.args.begin();
	     it != dir.args.end(); ++it) {
		if (!isValidMethod(*it)) {
			throw std::runtime_error("Invalid HTTP method '" + *it +
			                         "'");
		}
		loc.addAllowedMethod(*it);
	}
}

void Parser::parseAutoindex(const Directive& dir, LocationConfig& loc) {
	requireArgs(dir, 1, 1);
	if (dir.args[0] != "on" && dir.args[0] != "off") {
		throw std::runtime_error(
		    "Directive 'autoindex' must be 'on' or 'off'");
	}
	loc.setAutoindex(dir.args[0] == "on");
}

void Parser::parseReturn(const Directive& dir, LocationConfig& loc) {
	requireArgs(dir, 1, 2);
	if (dir.args.size() == 2) {
		int code = Utils::toInt(dir.args[0]);
		if (!isValidRedirectCode(code)) {
			throw std::runtime_error("Invalid redirect status code '" +
			                         dir.args[0] + "'");
		}
		loc.setRedirect(code, dir.args[1]);
	} else {
		loc.setRedirect(LocationConfig::StatusCodes::DEFAULT, dir.args[0]);
	}
}

void Parser::parseUploadEnable(const Directive& dir, LocationConfig& loc) {
	requireArgs(dir, 1, 1);
	if (dir.args[0] != "on" && dir.args[0] != "off") {
		throw std::runtime_error(
		    "Directive 'upload_enable' must be 'on' or 'off'");
	}
	loc.setUploadEnable(dir.args[0] == "on");
}

void Parser::parseUploadStore(const Directive& dir, LocationConfig& loc) {
	requireArgs(dir, 1, 1);
	loc.setUploadStore(dir.args[0]);
}

void Parser::parseCgiExt(const Directive& dir, LocationConfig& loc) {
	requireArgs(dir, 2, 2);
	std::string ext = dir.args[0];
	if (ext.empty()) {
		throw std::runtime_error(
		    "Empty CGI extension");
	}
	if (ext[0] != '.') {
		ext = "." + ext;
	}
	if (loc.getCgiExt().find(ext) != loc.getCgiExt().end()) {
		throw std::runtime_error("Duplicate CGI extension '" + ext +
		                         "'");
	}
	loc.addCgiExt(ext, dir.args[1]);
}

size_t Parser::parseClientMaxBodySize(const Directive& dir) {
	requireArgs(dir, 1, 1);
	return Utils::parseSize(dir.args[0]);
}

void Parser::finalizeLocation(
    LocationDraft& location, const ServerConfig& server) {
	LocationConfig& config = location.config;
	if (!location.configured.count("root")) {
		config.setRoot(server.getRoot());
	}
	if (!location.configured.count("index")) {
		config.setIndex(server.getIndex());
	}
	if (!location.configured.count("client_max_body_size")) {
		config.setClientMaxBodySize(server.getClientMaxBodySize());
	}
	if (!location.configured.count("allow_methods")) {
		config.addAllowedMethod("GET");
	}
}

std::string Parser::normalizeHost(const std::string& host) {
	if (host == "localhost") return "127.0.0.1";

	std::string address;
	size_t start = 0;
	size_t octets = 0;
	while (start < host.size()) {
		const size_t dot = host.find('.', start);
		const std::string octet = host.substr(start, dot - start);
		if (octet.empty() || octet.size() > 3 ||
		    octet.find_first_not_of("0123456789") != std::string::npos) {
			break;
		}
		const int number = Utils::toInt(octet);
		if (number > 255) break;

		if (octets++ != 0) address += '.';
		address += Utils::toString(number);
		if (dot == std::string::npos) {
			if (octets == 4) return address;
			break;
		}
		start = dot + 1;
	}
	throw std::runtime_error("Invalid host '" + host + "'");
}

bool Parser::isValidPort(int port) {
	return port >= ServerConfig::Ports::MIN &&
	       port <= ServerConfig::Ports::MAX;
}

bool Parser::isValidMethod(const std::string& method) {
	return (method == "GET" || method == "POST" || method == "DELETE" ||
	        method == "HEAD" || method == "PUT");
}

bool Parser::isValidErrorCode(int code) {
	return code >= ServerConfig::StatusCodes::MIN &&
	       code <= ServerConfig::StatusCodes::MAX;
}

bool Parser::isValidRedirectCode(int code) {
	return code >= LocationConfig::StatusCodes::MIN &&
	       code <= LocationConfig::StatusCodes::MAX;
}

void Parser::requireArgs(const Directive& dir, size_t min, size_t max) {
	const size_t count = dir.args.size();
	if (count >= min && (max == 0 || count <= max)) {
		return;
	}

	std::string expected;
	if (max == 0) {
		expected = "at least " + Utils::toString(min);
	} else if (min == max) {
		expected = Utils::toString(min);
	} else {
		expected = Utils::toString(min) + " to " + Utils::toString(max);
	}
	throw std::runtime_error("Directive '" + dir.name + "' requires " + expected +
	                         (min == 1 && max <= 1 ? " argument" : " arguments"));
}
