#ifndef LEXER_HPP
#define LEXER_HPP

#include "parser/Token.hpp"
#include <string>
#include <vector>

class Lexer {
public:
	static std::vector<Token> tokenize(const std::string& text);

private:
	Lexer();
};

#endif
