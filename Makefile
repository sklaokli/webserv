NAME		:=	webserv

SRC_DIR		:=	src
OBJ_DIR		:=	build
INC_DIR		:=	include

SRC_MAIN	:=	main.cpp

SRC_CONFIG	:=	Config.cpp \
				ConfigParser.cpp \
				ServerConfig.cpp \
				LocationConfig.cpp

SRC_UTILS	:=	Logger.cpp \
				Utils.cpp

SRC			:=	$(addprefix $(SRC_DIR)/, $(SRC_MAIN)) \
				$(addprefix $(SRC_DIR)/config/, $(SRC_CONFIG)) \
				$(addprefix $(SRC_DIR)/utils/, $(SRC_UTILS))

OBJ			:=	$(SRC:$(SRC_DIR)/%.cpp=$(OBJ_DIR)/%.o)
DEP			:=	$(OBJ:%.o=%.d)

CXX			:=	c++
CXXFLAGS	:=	-Wall -Wextra -Werror -std=c++98 -pedantic
CPPFLAGS	:=	-I$(INC_DIR) -MMD -MP

ifeq ($(DEBUG), 1)
CXXFLAGS	+=	-g3 -fsanitize=address,undefined
endif

all: $(NAME)

$(NAME): $(OBJ)
	$(CXX) $(CXXFLAGS) $(OBJ) -o $@

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

clean:
	rm -rf $(OBJ_DIR)

fclean: clean
	rm -f $(NAME)

re: fclean
	$(MAKE) all

test: test-config

test-config: $(NAME)
	sh tests/config/test.sh ./$(NAME)

-include $(DEP)

.PHONY: all clean fclean re test test-config
