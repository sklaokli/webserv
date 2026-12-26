#include "config/ConfigParser.hpp"
#include "utils/Utils.hpp"
#include <cctype>
#include <limits>
#include <map>

ConfigParser::Token::Token(Type type, const std::string& value,
                           std::size_t line, std::size_t column)
    : type(type), value(value), line(line), column(column) {}

ConfigParser::Directive::Directive(const Token& nameToken,
                                   const std::vector<Token>& argTokens)
    : name(nameToken.value)
    , args()
    , line(nameToken.line)
    , column(nameToken.column) {
	args.reserve(argTokens.size());
	for (std::size_t i = 0; i < argTokens.size(); ++i) {
		args.push_back(argTokens[i].value);
	}
}

ConfigParser::Block::Block(const Token& nameToken,
                           const std::vector<Token>& argTokens)
    : name(nameToken.value)
    , args(argTokens)
    , directives()
    , children()
    , line(nameToken.line)
    , column(nameToken.column) {}

ConfigParser::ConfigParser(const std::string& text)
    : _tokens(tokenize(text)), _position(0) {}

ConfigParser::~ConfigParser() {}

std::vector<ServerConfig> ConfigParser::parse(const std::string& text) {
	ConfigParser parser(text);
	return buildServers(parser.parseBlocks());
}

std::runtime_error ConfigParser::configError(std::size_t line,
                                             std::size_t column,
                                             const std::string& message) {
	return std::runtime_error("Configuration error at " +
	                          Utils::toString(line) + ":" +
	                          Utils::toString(column) + ": " + message);
}

bool ConfigParser::isValueBoundary(char character) {
	return std::isspace(static_cast<unsigned char>(character)) ||
	       character == '#' || character == '{' || character == '}' ||
	       character == ';';
}

std::string ConfigParser::readQuotedValue(const std::string& text,
                                          std::size_t& position,
                                          std::size_t& line,
                                          std::size_t& lineStart) {
	const std::size_t startLine = line;
	const std::size_t startColumn = position - lineStart + 1;
	const char quote = text[position++];
	std::string value;
	while (position < text.size()) {
		char character = text[position++];
		if (character == '\0') {
			throw configError(line, position - lineStart, "Invalid null byte");
		}
		if (character == quote) {
			if (position < text.size() && !isValueBoundary(text[position])) {
				throw configError(line, position - lineStart + 1,
				                  "Expected a separator after quoted value");
			}
			return value;
		}
		if (character == '\\' && position < text.size() &&
		    (text[position] == quote || text[position] == '\\')) {
			character = text[position++];
		}
		if (character == '\n') {
			++line;
			lineStart = position;
		}
		value += character;
	}
	throw configError(startLine, startColumn, "Unterminated quoted value");
}

std::vector<ConfigParser::Token>
ConfigParser::tokenize(const std::string& text) {
	std::vector<Token> tokens;
	std::size_t line = 1;
	std::size_t lineStart = 0;
	std::size_t position = 0;
	while (position < text.size()) {
		const char character = text[position];
		const std::size_t column = position - lineStart + 1;
		if (character == '#') {
			while (position < text.size() && text[position] != '\n') {
				if (text[position] == '\0') {
					throw configError(line, position - lineStart + 1,
					                  "Invalid null byte");
				}
				++position;
			}
		} else if (std::isspace(static_cast<unsigned char>(character))) {
			if (character == '\n') {
				++line;
				lineStart = position + 1;
			}
			++position;
		} else if (character == '{' || character == '}' || character == ';') {
			Token::Type type = Token::SEMICOLON;
			if (character == '{') type = Token::OPEN_BRACE;
			if (character == '}') type = Token::CLOSE_BRACE;
			tokens.push_back(
			    Token(type, std::string(1, character), line, column));
			++position;
		} else if (character == '"' || character == '\'') {
			const std::size_t startLine = line;
			const std::string value =
			    readQuotedValue(text, position, line, lineStart);
			tokens.push_back(Token(Token::QUOTED, value, startLine, column));
		} else {
			const std::size_t start = position;
			do {
				if (text[position] == '\0') {
					throw configError(line, position - lineStart + 1,
					                  "Invalid null byte");
				}
				if (text[position] == '"' || text[position] == '\'') {
					throw configError(line, position - lineStart + 1,
					                  "Unexpected quote in unquoted value");
				}
				++position;
			} while (position < text.size() &&
			         !isValueBoundary(text[position]));
			tokens.push_back(Token(Token::WORD,
			                       text.substr(start, position - start), line,
			                       column));
		}
	}
	return tokens;
}

bool ConfigParser::isNext(Token::Type type) const {
	return _position < _tokens.size() && _tokens[_position].type == type;
}

const ConfigParser::Token& ConfigParser::expect(Token::Type type,
                                                const std::string& expected) {
	if (_position == _tokens.size()) {
		const std::string message =
		    "Reached end of file while expecting '" + expected + "'";
		if (!_tokens.empty()) {
			const Token& last = _tokens.back();
			throw configError(last.line, last.column, message);
		}
		throw std::runtime_error(message);
	}
	const Token& token = _tokens[_position];
	if (token.type != type ||
	    (type == Token::WORD && token.value != expected)) {
		throw configError(token.line, token.column,
		                  "Expected '" + expected + "', found '" + token.value +
		                      "'");
	}
	return _tokens[_position++];
}

std::vector<ConfigParser::Token> ConfigParser::readHeaderArgs() {
	std::vector<Token> args;
	while (isNext(Token::WORD) || isNext(Token::QUOTED)) {
		args.push_back(_tokens[_position++]);
	}
	return args;
}

ConfigParser::Block
ConfigParser::parseBlock(const Token& nameToken,
                         const std::vector<Token>& headerArgs) {
	expect(Token::OPEN_BRACE, "{");
	Block block(nameToken, headerArgs);
	while (_position < _tokens.size() && !isNext(Token::CLOSE_BRACE)) {
		if (!isNext(Token::WORD)) {
			const Token& token = _tokens[_position];
			throw configError(token.line, token.column,
			                  "Expected a directive name");
		}
		const Token& entryName = _tokens[_position++];
		const std::vector<Token> entryArgs = readHeaderArgs();
		if (isNext(Token::OPEN_BRACE)) {
			block.children.push_back(parseBlock(entryName, entryArgs));
		} else {
			expect(Token::SEMICOLON, ";");
			block.directives.push_back(Directive(entryName, entryArgs));
		}
	}
	expect(Token::CLOSE_BRACE, "}");
	return block;
}

std::vector<ConfigParser::Block> ConfigParser::parseBlocks() {
	std::vector<Block> blocks;
	while (_position < _tokens.size()) {
		const Token& nameToken = expect(Token::WORD, "server");
		const std::vector<Token> headerArgs = readHeaderArgs();
		blocks.push_back(parseBlock(nameToken, headerArgs));
	}
	return blocks;
}

std::vector<ServerConfig>
ConfigParser::buildServers(const std::vector<Block>& blocks) {
	if (blocks.empty()) {
		throw std::runtime_error("No server blocks found");
	}
	typedef std::set<std::string> NameSet;
	std::map<std::string, NameSet> namesByEndpoint;
	std::map<int, std::set<std::string> > hostsByPort;
	std::set<std::string> seenUnnamedEndpoints;
	std::vector<ServerConfig> servers;
	for (std::size_t i = 0; i < blocks.size(); ++i) {
		const Block& block = blocks[i];
		const ServerConfig server = buildServer(block);
		const int port = server.getPort();
		const std::string& host = server.getHost();
		std::set<std::string>& portHosts = hostsByPort[port];
		if ((host == "0.0.0.0" && !portHosts.empty() &&
		     !portHosts.count("0.0.0.0")) ||
		    (host != "0.0.0.0" && portHosts.count("0.0.0.0"))) {
			throw configError(
			    block.line, block.column,
			    "Conflicting wildcard and specific host on port " +
			        Utils::toString(port));
		}
		portHosts.insert(host);
		const std::string endpoint = server.getEndpoint();
		const std::vector<std::string>& names = server.getServerNames();
		if (names.empty() && !seenUnnamedEndpoints.insert(endpoint).second) {
			throw configError(block.line, block.column,
			                  "Duplicate unnamed server on " + endpoint);
		}
		NameSet& endpointNames = namesByEndpoint[endpoint];
		for (std::size_t j = 0; j < names.size(); ++j) {
			if (!endpointNames.insert(names[j]).second) {
				throw configError(block.line, block.column,
				                  "Duplicate server_name '" + names[j] +
				                      "' on " + endpoint);
			}
		}
		servers.push_back(server);
	}
	return servers;
}

ServerConfig ConfigParser::buildServer(const Block& block) {
	if (!block.args.empty()) {
		const Token& extra = block.args[0];
		throw configError(extra.line, extra.column,
		                  "Expected '{', found '" + extra.value + "'");
	}
	ServerConfig server;
	std::set<std::string> seenDirectives;
	std::set<std::string> seenNames;
	std::string listenHost;
	std::string host;

	for (std::size_t i = 0; i < block.directives.size(); ++i) {
		const Directive& directive = block.directives[i];
		try {
			applyServerDirective(directive, server, seenDirectives, seenNames,
			                     listenHost, host);
		} catch (const std::runtime_error& error) {
			throw configError(directive.line, directive.column, error.what());
		}
	}
	if (!host.empty() && !listenHost.empty() && host != listenHost) {
		throw configError(block.line, block.column,
		                  "Conflicting addresses in 'host' and 'listen'");
	}
	if (!host.empty()) {
		server.setHost(host);
	} else if (!listenHost.empty()) {
		server.setHost(listenHost);
	}

	std::set<std::string> seenPaths;
	for (std::size_t i = 0; i < block.children.size(); ++i) {
		const Block& child = block.children[i];
		if (child.name != "location") {
			throw configError(child.line, child.column,
			                  "Unknown block '" + child.name + "'");
		}
		const LocationConfig location = buildLocation(child, server);
		if (!seenPaths.insert(location.getPath()).second) {
			const Token& pathToken = child.args[0];
			throw configError(pathToken.line, pathToken.column,
			                  "Duplicate location path '" + location.getPath() +
			                      "'");
		}
		server.addLocation(location);
	}
	return server;
}

LocationConfig ConfigParser::buildLocation(const Block& block,
                                           const ServerConfig& server) {
	if (block.args.empty()) {
		throw configError(block.line, block.column, "Missing location path");
	}
	if (block.args.size() > 1) {
		const Token& extra = block.args[1];
		throw configError(extra.line, extra.column,
		                  "Expected '{', found '" + extra.value + "'");
	}
	const Token& pathToken = block.args[0];
	validateLocationPath(pathToken);
	if (!block.children.empty()) {
		const Block& child = block.children[0];
		throw configError(child.line, child.column,
		                  "Unexpected block '" + child.name + "' in location");
	}

	LocationConfig location(pathToken.value);
	std::set<std::string> seenDirectives;
	for (std::size_t i = 0; i < block.directives.size(); ++i) {
		const Directive& directive = block.directives[i];
		try {
			applyLocationDirective(directive, location, seenDirectives);
		} catch (const std::runtime_error& error) {
			throw configError(directive.line, directive.column, error.what());
		}
	}
	if (!seenDirectives.count("root") && !seenDirectives.count("alias")) {
		location.setRoot(server.getRoot());
	}
	if (!seenDirectives.count("index")) {
		location.setIndex(server.getIndex());
	}
	if (!seenDirectives.count("client_max_body_size")) {
		location.setClientMaxBodySize(server.getClientMaxBodySize());
	}
	if (!seenDirectives.count("allow_methods")) {
		location.addAllowedMethod("GET");
	}
	if (location.getUploadEnable() && location.getUploadStore().empty()) {
		throw configError(pathToken.line, pathToken.column,
		                  "Missing upload_store in location '" +
		                      location.getPath() + "'");
	}
	return location;
}

void ConfigParser::applyServerDirective(const Directive& directive,
                                        ServerConfig& server,
                                        std::set<std::string>& seenDirectives,
                                        std::set<std::string>& seenNames,
                                        std::string& listenHost,
                                        std::string& host) {
	if (directive.name != "server_name" && directive.name != "error_page") {
		requireUnique(directive.name, seenDirectives);
	}
	if (directive.name == "listen") {
		applyListen(directive, server, listenHost);
	} else if (directive.name == "host") {
		requireArgs(directive, 1, 1);
		host = normalizeHost(directive.args[0]);
	} else if (directive.name == "server_name") {
		applyServerName(directive, server, seenNames);
	} else if (directive.name == "client_max_body_size") {
		requireArgs(directive, 1, 1);
		server.setClientMaxBodySize(parseSize(directive.args[0]));
	} else if (directive.name == "root") {
		server.setRoot(requireNonEmptyArg(directive, "root"));
	} else if (directive.name == "index") {
		server.setIndex(validateIndex(directive));
	} else if (directive.name == "error_page") {
		applyErrorPage(directive, server);
	} else {
		throw std::runtime_error("Unknown directive '" + directive.name + "'");
	}
}

void ConfigParser::applyLocationDirective(
    const Directive& directive, LocationConfig& location,
    std::set<std::string>& seenDirectives) {
	if (directive.name != "cgi_ext") {
		requireUnique(directive.name, seenDirectives);
	}
	if (directive.name == "allow_methods") {
		applyAllowMethods(directive, location);
	} else if (directive.name == "root" || directive.name == "alias") {
		requireArgs(directive, 1, 1);
		if (seenDirectives.count("root") && seenDirectives.count("alias")) {
			throw std::runtime_error("root and alias are mutually exclusive");
		}
		if (directive.name == "root") {
			requireNonEmpty(directive.args[0], "root");
			location.setRoot(directive.args[0]);
		} else {
			requireNonEmpty(directive.args[0], "alias");
			location.setAlias(directive.args[0]);
		}
	} else if (directive.name == "index") {
		location.setIndex(validateIndex(directive));
	} else if (directive.name == "autoindex") {
		location.setAutoindex(parseOnOff(directive));
	} else if (directive.name == "return") {
		applyReturn(directive, location);
	} else if (directive.name == "client_max_body_size") {
		requireArgs(directive, 1, 1);
		location.setClientMaxBodySize(parseSize(directive.args[0]));
	} else if (directive.name == "upload_enable") {
		location.setUploadEnable(parseOnOff(directive));
	} else if (directive.name == "upload_store") {
		requireArgs(directive, 1, 1);
		location.setUploadStore(directive.args[0]);
	} else if (directive.name == "cgi_ext") {
		applyCgiExt(directive, location);
	} else {
		throw std::runtime_error("Unknown directive '" + directive.name +
		                         "' in location");
	}
}

void ConfigParser::applyListen(const Directive& directive, ServerConfig& server,
                               std::string& host) {
	requireArgs(directive, 1, 1);
	const std::string& arg = directive.args[0];
	const std::size_t colon = arg.find(':');
	std::string portText = arg;

	if (colon != std::string::npos) {
		host = colon == 0 ? "127.0.0.1" : normalizeHost(arg.substr(0, colon));
		portText = arg.substr(colon + 1);
	}
	const int port = Utils::toInt(portText);
	if (!ServerConfig::isValidPort(port)) {
		throw std::runtime_error("Invalid port '" + portText + "'");
	}
	server.setPort(port);
}

void ConfigParser::applyServerName(const Directive& directive,
                                   ServerConfig& server,
                                   std::set<std::string>& seenNames) {
	requireArgs(directive, 1, 0);
	for (std::vector<std::string>::const_iterator it = directive.args.begin();
	     it != directive.args.end(); ++it) {
		requireNonEmpty(*it, "server_name");
		const std::string lowered = toLower(*it);
		if (!seenNames.insert(lowered).second) {
			throw std::runtime_error("Duplicate server_name '" + lowered + "'");
		}
		server.addServerName(lowered);
	}
}

void ConfigParser::applyErrorPage(const Directive& directive,
                                  ServerConfig& server) {
	requireArgs(directive, 2, 0);
	const std::string& uri = directive.args.back();
	requireNonEmpty(uri, "error_page URI");
	for (std::vector<std::string>::const_iterator it = directive.args.begin();
	     it != directive.args.end() - 1; ++it) {
		const int code = Utils::toInt(*it);
		if (!ServerConfig::isValidErrorCode(code)) {
			throw std::runtime_error("Invalid HTTP error code '" + *it + "'");
		}
		if (server.getErrorPages().count(code)) {
			throw std::runtime_error("Duplicate error_page status code '" +
			                         *it + "'");
		}
		server.addErrorPage(code, uri);
	}
}

void ConfigParser::applyAllowMethods(const Directive& directive,
                                     LocationConfig& location) {
	requireArgs(directive, 1, 0);
	std::set<std::string> seenMethods;
	for (std::vector<std::string>::const_iterator it = directive.args.begin();
	     it != directive.args.end(); ++it) {
		if (!isValidMethod(*it)) {
			throw std::runtime_error("Invalid HTTP method '" + *it + "'");
		}
		if (!seenMethods.insert(*it).second) {
			throw std::runtime_error("Duplicate HTTP method '" + *it + "'");
		}
		location.addAllowedMethod(*it);
	}
}

void ConfigParser::applyReturn(const Directive& directive,
                               LocationConfig& location) {
	requireArgs(directive, 1, 2);
	if (directive.args.size() == 2) {
		const int code = Utils::toInt(directive.args[0]);
		if (!LocationConfig::isValidRedirectCode(code)) {
			throw std::runtime_error("Invalid redirect status code '" +
			                         directive.args[0] + "'");
		}
		requireNonEmpty(directive.args[1], "redirect URL");
		location.setRedirect(code, directive.args[1]);
	} else {
		requireNonEmpty(directive.args[0], "redirect URL");
		location.setRedirect(LocationConfig::DEFAULT_REDIRECT_CODE,
		                     directive.args[0]);
	}
}

void ConfigParser::applyCgiExt(const Directive& directive,
                               LocationConfig& location) {
	requireArgs(directive, 2, 2);
	std::string extension = directive.args[0];
	requireNonEmpty(extension, "CGI extension");
	if (extension[0] != '.') {
		extension = "." + extension;
	}
	if (extension.size() == 1) {
		throw std::runtime_error("Empty CGI extension");
	}
	requireNonEmpty(directive.args[1], "CGI handler");
	if (location.getCgiExt().find(extension) != location.getCgiExt().end()) {
		throw std::runtime_error("Duplicate CGI extension '" + extension + "'");
	}
	location.addCgiExt(extension, directive.args[1]);
}

bool ConfigParser::parseOnOff(const Directive& directive) {
	requireArgs(directive, 1, 1);
	if (directive.args[0] != "on" && directive.args[0] != "off") {
		throw std::runtime_error("Directive '" + directive.name +
		                         "' must be 'on' or 'off'");
	}
	return directive.args[0] == "on";
}

std::size_t ConfigParser::parseSize(const std::string& value) {
	if (value.empty()) {
		throw std::runtime_error("Empty size string");
	}
	std::size_t end = value.size();
	std::size_t multiplier = 1;
	const char suffix = value[end - 1];
	if (suffix == 'k' || suffix == 'K') {
		multiplier = 1024;
		--end;
	} else if (suffix == 'm' || suffix == 'M') {
		multiplier = 1024 * 1024;
		--end;
	} else if (suffix == 'g' || suffix == 'G') {
		multiplier = 1024 * 1024 * 1024;
		--end;
	}
	if (end == 0) {
		throw std::runtime_error("Invalid size: '" + value + "'");
	}

	const std::size_t maximum =
	    std::numeric_limits<std::size_t>::max() / multiplier;
	std::size_t size = 0;
	for (std::size_t i = 0; i < end; ++i) {
		if (value[i] < '0' || value[i] > '9') {
			throw std::runtime_error("Invalid character in size: '" + value +
			                         "'");
		}
		const std::size_t digit = static_cast<std::size_t>(value[i] - '0');
		if (size > maximum / 10 ||
		    (size == maximum / 10 && digit > maximum % 10)) {
			throw std::runtime_error("Size value causes integer overflow: '" +
			                         value + "'");
		}
		size = size * 10 + digit;
	}
	return size * multiplier;
}

std::string ConfigParser::normalizeHost(const std::string& host) {
	if (host == "localhost") return "127.0.0.1";

	std::string address;
	std::size_t start = 0;
	std::size_t octets = 0;
	while (start < host.size()) {
		const std::size_t dot = host.find('.', start);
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

std::string ConfigParser::toLower(const std::string& value) {
	std::string out = value;
	for (std::size_t i = 0; i < out.size(); ++i) {
		out[i] =
		    static_cast<char>(std::tolower(static_cast<unsigned char>(out[i])));
	}
	return out;
}

void ConfigParser::validateLocationPath(const Token& pathToken) {
	const std::string& path = pathToken.value;
	if (path.empty() || path[0] != '/') {
		throw configError(pathToken.line, pathToken.column,
		                  "Location path must start with '/'");
	}
	std::size_t pos = 0;
	while (pos < path.size()) {
		const std::size_t slash = path.find('/', pos);
		const std::string seg = (slash == std::string::npos)
		                            ? path.substr(pos)
		                            : path.substr(pos, slash - pos);
		if (seg == "." || seg == "..") {
			throw configError(
			    pathToken.line, pathToken.column,
			    "Location path must not contain '.' or '..' segments");
		}
		if (slash == std::string::npos) break;
		pos = slash + 1;
	}
}

std::string ConfigParser::validateIndex(const Directive& directive) {
	const std::string value = requireNonEmptyArg(directive, "index");
	if (value == "." || value == ".." || value.find('/') != std::string::npos ||
	    value.find('\\') != std::string::npos) {
		throw std::runtime_error("Invalid index filename '" + value + "'");
	}
	return value;
}

void ConfigParser::requireUnique(const std::string& name,
                                 std::set<std::string>& seenDirectives) {
	if (!seenDirectives.insert(name).second) {
		throw std::runtime_error("Duplicate directive '" + name + "'");
	}
}

void ConfigParser::requireArgs(const Directive& directive, std::size_t min,
                               std::size_t max) {
	const std::size_t count = directive.args.size();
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
	throw std::runtime_error(
	    "Directive '" + directive.name + "' requires " + expected +
	    (min == 1 && max <= 1 ? " argument" : " arguments"));
}

void ConfigParser::requireNonEmpty(const std::string& value,
                                   const std::string& label) {
	if (value.empty()) {
		throw std::runtime_error("Empty " + label);
	}
}

const std::string& ConfigParser::requireNonEmptyArg(const Directive& directive,
                                                    const std::string& label) {
	requireArgs(directive, 1, 1);
	requireNonEmpty(directive.args[0], label);
	return directive.args[0];
}

bool ConfigParser::isValidMethod(const std::string& method) {
	return method == "GET" || method == "POST" || method == "DELETE" ||
	       method == "HEAD" || method == "PUT";
}
