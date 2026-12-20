NAME		:=	webserv

SRC_DIR		:=	src
OBJ_DIR		:=	build
INC_DIR		:=	include

SRC_MAIN	:=	main.cpp

SRC_CONFIG	:=	Config.cpp \
				ConfigParser.cpp \
				ServerConfig.cpp \
				LocationConfig.cpp

SRC_SERVER	:=	Poller.cpp \
				ListenSocket.cpp \
				Connection.cpp \
				Server.cpp

SRC_UTILS	:=	Logger.cpp \
				Utils.cpp

SRC			:=	$(addprefix $(SRC_DIR)/, $(SRC_MAIN)) \
				$(addprefix $(SRC_DIR)/config/, $(SRC_CONFIG)) \
				$(addprefix $(SRC_DIR)/server/, $(SRC_SERVER)) \
				$(addprefix $(SRC_DIR)/utils/, $(SRC_UTILS))

HDR_CONFIG	:=	Config.hpp \
				ConfigParser.hpp \
				ServerConfig.hpp \
				LocationConfig.hpp

HDR_SERVER	:=	IEventHandler.hpp \
				IRequestHandler.hpp \
				Poller.hpp \
				ListenSocket.hpp \
				Connection.hpp \
				Server.hpp

HDR_UTILS	:=	Logger.hpp \
				Utils.hpp

HDR			:=	$(addprefix $(INC_DIR)/config/, $(HDR_CONFIG)) \
				$(addprefix $(INC_DIR)/server/, $(HDR_SERVER)) \
				$(addprefix $(INC_DIR)/utils/, $(HDR_UTILS))

OBJ			:=	$(SRC:$(SRC_DIR)/%.cpp=$(OBJ_DIR)/%.o)
DEP			:=	$(OBJ:%.o=%.d)

CXX					:=	c++
CLANG_FORMAT_VER	:=	18.1.8
VENV_DIR			:=	.venv
CLANG_FORMAT		?=	$(shell test -x $(VENV_DIR)/bin/clang-format && echo $(VENV_DIR)/bin/clang-format || echo clang-format)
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

test: test-config test-poller test-connection test-server

test-config: $(NAME)
	sh tests/config/test.sh ./$(NAME)

test-poller: $(OBJ_DIR)/server/Poller.o $(OBJ_DIR)/utils/Logger.o $(OBJ_DIR)/utils/Utils.o
	@mkdir -p $(OBJ_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) tests/server/test_poller.cpp \
		$(OBJ_DIR)/server/Poller.o $(OBJ_DIR)/utils/Logger.o \
		$(OBJ_DIR)/utils/Utils.o -o $(OBJ_DIR)/test_poller
	./$(OBJ_DIR)/test_poller

test-connection: $(filter-out $(OBJ_DIR)/main.o, $(OBJ))
	@mkdir -p $(OBJ_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) tests/server/test_connection.cpp \
		$(filter-out $(OBJ_DIR)/main.o, $(OBJ)) -o $(OBJ_DIR)/test_connection
	./$(OBJ_DIR)/test_connection

test-server: $(NAME)
	python3 tests/server/test_server.py ./$(NAME)

test-valgrind: $(NAME)
	python3 tests/server/test_server.py --valgrind ./$(NAME)

setup:
	git config core.hooksPath .githooks
	@if [ ! -x "$(VENV_DIR)/bin/clang-format" ]; then \
		(python3 -m venv "$(VENV_DIR)" 2>/dev/null || ( \
			rm -rf "$(VENV_DIR)" && \
			python3 -m venv --without-pip "$(VENV_DIR)" && \
			curl -fsSL https://bootstrap.pypa.io/get-pip.py -o "$(VENV_DIR)/get-pip.py" && \
			"$(VENV_DIR)/bin/python3" "$(VENV_DIR)/get-pip.py" && \
			rm -f "$(VENV_DIR)/get-pip.py" \
		)) && \
		"$(VENV_DIR)/bin/pip" install "clang-format==$(CLANG_FORMAT_VER)"; \
	fi

format:
	$(CLANG_FORMAT) -i $(SRC) $(HDR)

format-check:
	$(CLANG_FORMAT) --dry-run --Werror $(SRC) $(HDR)

-include $(DEP)

.PHONY: all clean fclean re test test-config test-poller test-connection test-server test-valgrind setup format format-check
