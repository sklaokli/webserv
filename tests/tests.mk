TEST_DIR			:=	tests
TEST_OBJ			:=	$(filter-out $(OBJ_DIR)/main.o, $(OBJ))
TEST_HARNESS_OBJ	:=	$(OBJ_DIR)/tests/common/TestHarness.o
TEST_PARSER_OBJ		:=	$(OBJ_DIR)/tests/http/test_parser.o
TEST_ROUTER_OBJ		:=	$(OBJ_DIR)/tests/http/test_router.o
TEST_UPLOAD_OBJ		:=	$(OBJ_DIR)/tests/http/test_upload.o
TEST_CGI_OBJ		:=	$(OBJ_DIR)/tests/cgi/test_cgi.o
TEST_POLLER_OBJ		:=	$(OBJ_DIR)/tests/server/test_poller.o
TEST_CONN_OBJ		:=	$(OBJ_DIR)/tests/server/test_connection.o
TEST_MAIN_OBJS		:=	$(TEST_PARSER_OBJ) \
						$(TEST_ROUTER_OBJ) \
						$(TEST_UPLOAD_OBJ) \
						$(TEST_CGI_OBJ) \
						$(TEST_POLLER_OBJ) \
						$(TEST_CONN_OBJ)
TEST_CPPFLAGS		:=	-I$(INC_DIR) -I$(TEST_DIR)
TEST_FLAGS			:=	$(if $(DETAILS),--details,)
VALGRIND			:=	valgrind -q --leak-check=full --show-leak-kinds=all --errors-for-leak-kinds=all --error-exitcode=42

TEST_FMT_FILES		:=	$(TEST_DIR)/common/TestHarness.hpp \
						$(TEST_DIR)/common/TestHarness.cpp \
						$(TEST_DIR)/cgi/test_cgi.cpp \
						$(TEST_DIR)/http/test_parser.cpp \
						$(TEST_DIR)/http/test_router.cpp \
						$(TEST_DIR)/http/test_upload.cpp \
						$(TEST_DIR)/server/test_poller.cpp \
						$(TEST_DIR)/server/test_connection.cpp

$(OBJ_DIR)/tests/%.o: $(TEST_DIR)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(TEST_CPPFLAGS) -MMD -MP $(CXXFLAGS) -c $< -o $@

$(OBJ_DIR)/test_parser: $(TEST_PARSER_OBJ) $(TEST_HARNESS_OBJ) $(TEST_OBJ)
	$(CXX) $(CXXFLAGS) $^ -o $@

$(OBJ_DIR)/test_router: $(TEST_ROUTER_OBJ) $(TEST_HARNESS_OBJ) $(TEST_OBJ)
	$(CXX) $(CXXFLAGS) $^ -o $@

$(OBJ_DIR)/test_upload: $(TEST_UPLOAD_OBJ) $(TEST_HARNESS_OBJ) $(TEST_OBJ)
	$(CXX) $(CXXFLAGS) $^ -o $@

$(OBJ_DIR)/test_cgi: $(TEST_CGI_OBJ) $(TEST_HARNESS_OBJ) $(TEST_OBJ)
	$(CXX) $(CXXFLAGS) $^ -o $@

$(OBJ_DIR)/test_poller: $(TEST_POLLER_OBJ) $(TEST_HARNESS_OBJ) $(OBJ_DIR)/server/Poller.o $(OBJ_DIR)/utils/Logger.o $(OBJ_DIR)/utils/Utils.o
	$(CXX) $(CXXFLAGS) $^ -o $@

$(OBJ_DIR)/test_connection: $(TEST_CONN_OBJ) $(TEST_HARNESS_OBJ) $(TEST_OBJ)
	$(CXX) $(CXXFLAGS) $^ -o $@

test: $(NAME) $(OBJ_DIR)/test_parser $(OBJ_DIR)/test_router $(OBJ_DIR)/test_upload $(OBJ_DIR)/test_cgi $(OBJ_DIR)/test_poller $(OBJ_DIR)/test_connection
	@VALGRIND="$(VALGRIND)" sh $(TEST_DIR)/run_tests.sh $(TEST_FLAGS) ./$(NAME) $(OBJ_DIR)

test-config: $(NAME)
	@VALGRIND="$(VALGRIND)" sh $(TEST_DIR)/run_tests.sh --suite config $(TEST_FLAGS) ./$(NAME) $(OBJ_DIR)

test-http: test-parser test-router test-upload

test-parser: $(OBJ_DIR)/test_parser
	@VALGRIND="$(VALGRIND)" sh $(TEST_DIR)/run_tests.sh --suite parser $(TEST_FLAGS) ./$(NAME) $(OBJ_DIR)

test-router: $(OBJ_DIR)/test_router
	@VALGRIND="$(VALGRIND)" sh $(TEST_DIR)/run_tests.sh --suite router $(TEST_FLAGS) ./$(NAME) $(OBJ_DIR)

test-upload: $(OBJ_DIR)/test_upload
	@VALGRIND="$(VALGRIND)" sh $(TEST_DIR)/run_tests.sh --suite upload $(TEST_FLAGS) ./$(NAME) $(OBJ_DIR)

test-cgi: $(OBJ_DIR)/test_cgi
	@VALGRIND="$(VALGRIND)" sh $(TEST_DIR)/run_tests.sh --suite cgi $(TEST_FLAGS) ./$(NAME) $(OBJ_DIR)

test-server: test-poller test-connection test-server-e2e

test-poller: $(OBJ_DIR)/test_poller
	@VALGRIND="$(VALGRIND)" sh $(TEST_DIR)/run_tests.sh --suite poller $(TEST_FLAGS) ./$(NAME) $(OBJ_DIR)

test-connection: $(OBJ_DIR)/test_connection
	@VALGRIND="$(VALGRIND)" sh $(TEST_DIR)/run_tests.sh --suite connection $(TEST_FLAGS) ./$(NAME) $(OBJ_DIR)

test-server-e2e: $(NAME)
	@VALGRIND="$(VALGRIND)" sh $(TEST_DIR)/run_tests.sh --suite server-e2e $(TEST_FLAGS) ./$(NAME) $(OBJ_DIR)

test-server-valgrind: $(NAME)
	@VALGRIND="$(VALGRIND)" sh $(TEST_DIR)/run_tests.sh --suite server-valgrind $(TEST_FLAGS) ./$(NAME) $(OBJ_DIR)

test-valgrind: test-server-valgrind

-include $(TEST_HARNESS_OBJ:%.o=%.d) $(TEST_MAIN_OBJS:%.o=%.d)

.PHONY: test test-config test-http test-parser test-router test-upload test-cgi test-server test-poller test-connection test-server-e2e test-server-valgrind test-valgrind
