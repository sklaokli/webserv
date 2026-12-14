NAME		:=	webserv

SRC_DIR		:=	src
OBJ_DIR		:=	bin
INC_DIR		:=	include

SRC_MAIN	:=	main.cpp

SRC_CONFIG	:=	Config.cpp \
				ServerConfig.cpp \
				LocationConfig.cpp

SRC_PARSER	:=	Lexer.cpp \
				Parser.cpp

SRC_UTILS	:=	Logger.cpp \
				Utils.cpp

SRC			:=	$(addprefix $(SRC_DIR)/, $(SRC_MAIN)) \
				$(addprefix $(SRC_DIR)/config/, $(SRC_CONFIG)) \
				$(addprefix $(SRC_DIR)/parser/, $(SRC_PARSER)) \
				$(addprefix $(SRC_DIR)/utils/, $(SRC_UTILS))

OBJ			:=	$(SRC:$(SRC_DIR)/%.cpp=$(OBJ_DIR)/%.o)
DEP			:=	$(OBJ:%.o=%.d)

CXX			:=	c++
CXXFLAGS	+=	-Wall -Wextra -Werror
CXXFLAGS	+=	-std=c++98 -pedantic
CXXFLAGS	+=	-MMD -MP
CXXFLAGS	+=	-I$(INC_DIR)

all: $(NAME)

$(NAME): $(OBJ)
	$(CXX) $(CXXFLAGS) $(OBJ) -o $(NAME)

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

clean:
	rm -rf $(OBJ_DIR)

fclean: clean
	rm -f $(NAME)

re: fclean all

test-config: $(NAME)
	sh tests/test_config.sh ./$(NAME)

-include $(DEP)

.PHONY: all clean fclean re test-config
