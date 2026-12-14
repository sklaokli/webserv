#include "parser/Lexer.hpp"
#include "utils/Utils.hpp"
#include <cctype>
#include <stdexcept>

static std::runtime_error parseError(
    size_t line, size_t column, const std::string& message) {
	return std::runtime_error("Configuration error at " + Utils::toString(line) +
	                          ":" + Utils::toString(column) + ": " + message);
}

static bool isValueBoundary(char character) {
	return std::isspace(static_cast<unsigned char>(character)) ||
	       character == '#' || character == '{' || character == '}' ||
	       character == ';';
}

static std::string readQuotedValue(
    const std::string& text, size_t& position, size_t& line, size_t& lineStart) {
	const size_t startLine = line;
	const size_t startColumn = position - lineStart + 1;
	const char quote = text[position++];
	std::string value;
	while (position < text.size()) {
		char character = text[position++];
		if (character == '\0') {
			throw parseError(line, position - lineStart, "Invalid null byte");
		}
		if (character == quote) {
			if (position < text.size() && !isValueBoundary(text[position])) {
				throw parseError(line, position - lineStart + 1,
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
	throw parseError(startLine, startColumn, "Unterminated quoted value");
}

std::vector<Token> Lexer::tokenize(const std::string& text) {
	std::vector<Token> tokens;
	size_t line = 1;
	size_t lineStart = 0;
	size_t position = 0;
	while (position < text.size()) {
		const char character = text[position];
		const size_t column = position - lineStart + 1;
		if (character == '#') {
			while (position < text.size() && text[position] != '\n') {
				++position;
			}
		} else if (std::isspace(static_cast<unsigned char>(character))) {
			if (character == '\n') {
				++line;
				lineStart = position + 1;
			}
			++position;
		} else if (character == '{' || character == '}' || character == ';') {
			Token::Kind kind = Token::SEMICOLON;
			if (character == '{') kind = Token::OPEN_BRACE;
			if (character == '}') kind = Token::CLOSE_BRACE;
			tokens.push_back(Token(kind, std::string(1, character), line, column));
			++position;
		} else if (character == '"' || character == '\'') {
			const size_t startLine = line;
			const std::string value = readQuotedValue(text, position, line, lineStart);
			tokens.push_back(Token(Token::QUOTED, value, startLine, column));
		} else {
			const size_t start = position;
			do {
				if (text[position] == '\0') {
					throw parseError(line, position - lineStart + 1, "Invalid null byte");
				}
				++position;
			} while (position < text.size() && !isValueBoundary(text[position]));
			tokens.push_back(
			    Token(Token::WORD, text.substr(start, position - start), line, column));
		}
	}
	return tokens;
}
