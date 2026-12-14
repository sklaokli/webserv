#ifndef TOKEN_HPP
#define TOKEN_HPP

#include <cstddef>
#include <string>

struct Token {
	enum Kind { WORD, QUOTED, OPEN_BRACE, CLOSE_BRACE, SEMICOLON };

	Kind kind;
	std::string value;
	std::size_t line;
	std::size_t column;

	Token(Kind kind, const std::string& value, std::size_t line, std::size_t column)
	    : kind(kind), value(value), line(line), column(column) {}
};

#endif
