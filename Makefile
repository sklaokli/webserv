NAME		:=	webserv

SRC_DIR		:=	src
OBJ_DIR		:=	build
INC_DIR		:=	include

SRC_MAIN	:=	main.cpp

SRC_CONFIG	:=	Config.cpp \
				ConfigParser.cpp \
				ServerConfig.cpp \
				LocationConfig.cpp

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
				$(addprefix $(SRC_DIR)/config/, $(SRC_CONFIG)) \
				$(addprefix $(SRC_DIR)/http/, $(SRC_HTTP)) \
				$(addprefix $(SRC_DIR)/utils/, $(SRC_UTILS))

HDR_CONFIG	:=	Config.hpp \
				ConfigParser.hpp \
				ServerConfig.hpp \
				LocationConfig.hpp

HDR_HTTP	:=	AutoIndex.hpp \
				FileMethodHandler.hpp \
				HttpResponse.hpp \
				MimeTypes.hpp \
				MultipartParser.hpp \
				PathResolver.hpp \
				Router.hpp

HDR_UTILS	:=	Logger.hpp \
				Utils.hpp

HDR			:=	$(addprefix $(INC_DIR)/config/, $(HDR_CONFIG)) \
				$(addprefix $(INC_DIR)/http/, $(HDR_HTTP)) \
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

TEST_SRC	:=	$(filter-out $(SRC_DIR)/main.cpp, $(SRC))

test: test-config test-router test-upload

test-config: $(NAME)
	sh tests/config/test.sh ./$(NAME)

test-router: tests/router/test.cpp $(TEST_SRC) $(HDR)
	@mkdir -p $(OBJ_DIR)
	$(CXX) -I$(INC_DIR) $(CXXFLAGS) tests/router/test.cpp $(TEST_SRC) -o $(OBJ_DIR)/test_router
	./$(OBJ_DIR)/test_router

test-upload: tests/upload/test.cpp $(TEST_SRC) $(HDR)
	@mkdir -p $(OBJ_DIR)
	$(CXX) -I$(INC_DIR) $(CXXFLAGS) tests/upload/test.cpp $(TEST_SRC) -o $(OBJ_DIR)/test_upload
	./$(OBJ_DIR)/test_upload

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
	$(CLANG_FORMAT) -i $(SRC) $(HDR) tests/router/test.cpp tests/upload/test.cpp

format-check:
	$(CLANG_FORMAT) --dry-run --Werror $(SRC) $(HDR) tests/router/test.cpp tests/upload/test.cpp

-include $(DEP)

.PHONY: all clean fclean re test test-config test-router test-upload setup format format-check
