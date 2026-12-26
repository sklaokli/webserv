#ifndef CONFIGPARSER_HPP
#define CONFIGPARSER_HPP

#include "config/LocationConfig.hpp"
#include "config/ServerConfig.hpp"
#include <cstddef>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

class ConfigParser {
public:
	static std::vector<ServerConfig> parse(const std::string& text);

private:
	struct Token {
		enum Type { WORD, QUOTED, OPEN_BRACE, CLOSE_BRACE, SEMICOLON };

		Type type;
		std::string value;
		std::size_t line;
		std::size_t column;

		Token(Type, const std::string&, std::size_t, std::size_t);
	};

	struct Directive {
		std::string name;
		std::vector<std::string> args;
		std::size_t line;
		std::size_t column;

		Directive(const Token&, const std::vector<Token>&);
	};

	struct Block {
		std::string name;
		std::vector<Token> args;
		std::vector<Directive> directives;
		std::vector<Block> children;
		std::size_t line;
		std::size_t column;

		Block(const Token&, const std::vector<Token>&);
	};

	std::vector<Token> _tokens;
	std::size_t _position;

	ConfigParser();
	explicit ConfigParser(const std::string& text);
	ConfigParser(const ConfigParser&);
	ConfigParser& operator=(const ConfigParser&);
	~ConfigParser();

	bool isNext(Token::Type) const;
	const Token& expect(Token::Type, const std::string&);
	std::vector<Token> readHeaderArgs();
	Block parseBlock(const Token&, const std::vector<Token>&);
	std::vector<Block> parseBlocks();

	static std::vector<Token> tokenize(const std::string&);
	static std::string readQuotedValue(const std::string&, std::size_t&,
	                                   std::size_t&, std::size_t&);
	static bool isValueBoundary(char);
	static std::runtime_error configError(std::size_t, std::size_t,
	                                      const std::string&);

	static std::vector<ServerConfig> buildServers(const std::vector<Block>&);
	static ServerConfig buildServer(const Block&);
	static LocationConfig buildLocation(const Block&, const ServerConfig&);

	static void applyServerDirective(const Directive&, ServerConfig&,
	                                 std::set<std::string>&,
	                                 std::set<std::string>&, std::string&,
	                                 std::string&);
	static void applyLocationDirective(const Directive&, LocationConfig&,
	                                   std::set<std::string>&);

	static void applyListen(const Directive&, ServerConfig&, std::string&);
	static void applyServerName(const Directive&, ServerConfig&,
	                            std::set<std::string>&);
	static void applyErrorPage(const Directive&, ServerConfig&);
	static void applyAllowMethods(const Directive&, LocationConfig&);
	static void applyReturn(const Directive&, LocationConfig&);
	static void applyCgiExt(const Directive&, LocationConfig&);

	static bool parseOnOff(const Directive&);
	static std::size_t parseSize(const std::string&);
	static std::string normalizeHost(const std::string&);
	static std::string toLower(const std::string&);
	static void validateLocationPath(const Token&);
	static std::string validateIndex(const Directive&);
	static void requireUnique(const std::string&, std::set<std::string>&);
	static void requireArgs(const Directive&, std::size_t, std::size_t);
	static void requireNonEmpty(const std::string&, const std::string&);
	static const std::string& requireNonEmptyArg(const Directive&,
	                                             const std::string&);

	static bool isValidMethod(const std::string&);
};

#endif
