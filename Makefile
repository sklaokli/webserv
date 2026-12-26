NAME		:=	webserv

SRC_DIR		:=	src
OBJ_DIR		:=	build
INC_DIR		:=	include

SRC_MAIN	:=	main.cpp

SRC_CGI		:=	CgiHandler.cpp

SRC_CONFIG	:=	Config.cpp \
				ConfigParser.cpp \
				ServerConfig.cpp \
				LocationConfig.cpp

SRC_SERVER	:=	Poller.cpp \
				ListenSocket.cpp \
				Connection.cpp \
				Server.cpp

SRC_HTTP	:=	AutoIndex.cpp \
				FileMethodHandler.cpp \
				HttpResponse.cpp \
				MimeTypes.cpp \
				MultipartParser.cpp \
				PathResolver.cpp \
				Router.cpp

SRC_UTILS	:=	Logger.cpp \
				Utils.cpp

SRC			:=	$(addprefix $(SRC_DIR)/, $(SRC_MAIN)) \
				$(addprefix $(SRC_DIR)/cgi/, $(SRC_CGI)) \
				$(addprefix $(SRC_DIR)/config/, $(SRC_CONFIG)) \
				$(addprefix $(SRC_DIR)/server/, $(SRC_SERVER)) \
				$(addprefix $(SRC_DIR)/http/, $(SRC_HTTP)) \
				$(addprefix $(SRC_DIR)/utils/, $(SRC_UTILS))

HDR_CGI		:=	CgiHandler.hpp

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

HDR_HTTP	:=	AutoIndex.hpp \
				FileMethodHandler.hpp \
				HttpResponse.hpp \
				MimeTypes.hpp \
				MultipartParser.hpp \
				PathResolver.hpp \
				Router.hpp

HDR_UTILS	:=	Logger.hpp \
				Utils.hpp

HDR			:=	$(addprefix $(INC_DIR)/cgi/, $(HDR_CGI)) \
				$(addprefix $(INC_DIR)/config/, $(HDR_CONFIG)) \
				$(addprefix $(INC_DIR)/server/, $(HDR_SERVER)) \
				$(addprefix $(INC_DIR)/http/, $(HDR_HTTP)) \
				$(addprefix $(INC_DIR)/utils/, $(HDR_UTILS))

OBJ			:=	$(SRC:$(SRC_DIR)/%.cpp=$(OBJ_DIR)/%.o)
DEP			:=	$(OBJ:%.o=%.d)

CXX					:=	c++
VALGRIND			:=	valgrind -q --leak-check=full --show-leak-kinds=all --errors-for-leak-kinds=all --error-exitcode=42
CLANG_FORMAT_VER	:=	18.1.8
VENV_DIR			:=	.venv
CLANG_FORMAT		?=	$(shell test -x $(VENV_DIR)/bin/clang-format && echo $(VENV_DIR)/bin/clang-format || echo clang-format)
CXXFLAGS	:=	-Wall -Wextra -Werror -std=c++98 -pedantic
CPPFLAGS	:=	-I$(INC_DIR) -MMD -MP

ifeq ($(DEBUG), 1)
CXXFLAGS	+=	-g3 -O0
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

TEST_OBJ	:=	$(filter-out $(OBJ_DIR)/main.o, $(OBJ))

test: test-config test-http test-cgi test-poller test-connection test-server

test-config: $(NAME)
	RUNNER="$(VALGRIND)" sh tests/config/test.sh ./$(NAME)

test-http: test-router test-upload

test-router: tests/http/router.cpp $(TEST_OBJ)
	$(CXX) -I$(INC_DIR) $(CXXFLAGS) tests/http/router.cpp $(TEST_OBJ) -o $(OBJ_DIR)/test_router
	$(VALGRIND) ./$(OBJ_DIR)/test_router

test-upload: tests/http/upload.cpp $(TEST_OBJ)
	$(CXX) -I$(INC_DIR) $(CXXFLAGS) tests/http/upload.cpp $(TEST_OBJ) -o $(OBJ_DIR)/test_upload
	$(VALGRIND) ./$(OBJ_DIR)/test_upload

test-cgi: $(OBJ_DIR)/cgi/CgiHandler.o $(OBJ_DIR)/utils/Utils.o tests/cgi/test.cpp
	$(CXX) -I$(INC_DIR) $(CXXFLAGS) tests/cgi/test.cpp $(OBJ_DIR)/cgi/CgiHandler.o $(OBJ_DIR)/utils/Utils.o -o $(OBJ_DIR)/test_cgi
	$(VALGRIND) --child-silent-after-fork=yes ./$(OBJ_DIR)/test_cgi

test-poller: tests/server/test_poller.cpp $(OBJ_DIR)/server/Poller.o $(OBJ_DIR)/utils/Logger.o $(OBJ_DIR)/utils/Utils.o
	$(CXX) -I$(INC_DIR) $(CXXFLAGS) tests/server/test_poller.cpp \
		$(OBJ_DIR)/server/Poller.o $(OBJ_DIR)/utils/Logger.o \
		$(OBJ_DIR)/utils/Utils.o -o $(OBJ_DIR)/test_poller
	$(VALGRIND) ./$(OBJ_DIR)/test_poller

test-connection: tests/server/test_connection.cpp $(TEST_OBJ)
	$(CXX) -I$(INC_DIR) $(CXXFLAGS) tests/server/test_connection.cpp $(TEST_OBJ) -o $(OBJ_DIR)/test_connection
	$(VALGRIND) ./$(OBJ_DIR)/test_connection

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
	$(CLANG_FORMAT) -i $(SRC) $(HDR) tests/cgi/test.cpp tests/http/router.cpp tests/http/upload.cpp tests/server/test_poller.cpp tests/server/test_connection.cpp

-include $(DEP)

.PHONY: all clean fclean re test test-config test-http test-router test-upload test-cgi test-poller test-connection test-server test-valgrind setup format
