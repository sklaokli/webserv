TEST_DIR			:=	tests
TEST_OBJ			:=	$(filter-out $(OBJ_DIR)/main.o, $(OBJ))
TEST_HARNESS_OBJ	:=	$(OBJ_DIR)/tests/common/TestHarness.o
TEST_CPPFLAGS		:=	-I$(INC_DIR) -I$(TEST_DIR)
TEST_FLAGS			:=	$(if $(DETAILS),--details,)
VALGRIND			:=	valgrind -q --leak-check=full --show-leak-kinds=all --errors-for-leak-kinds=all --error-exitcode=42

TEST_FMT_FILES		:=	$(TEST_DIR)/common/TestHarness.hpp \
						$(TEST_DIR)/common/TestHarness.cpp \
						$(TEST_DIR)/cgi/test_cgi.cpp \
						$(TEST_DIR)/http/test_router.cpp \
						$(TEST_DIR)/http/test_upload.cpp \
						$(TEST_DIR)/server/test_poller.cpp \
						$(TEST_DIR)/server/test_connection.cpp

$(OBJ_DIR)/tests/%.o: $(TEST_DIR)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(TEST_CPPFLAGS) -MMD -MP $(CXXFLAGS) -c $< -o $@

$(OBJ_DIR)/test_router: $(TEST_DIR)/http/test_router.cpp $(TEST_HARNESS_OBJ) $(TEST_OBJ)
	$(CXX) $(TEST_CPPFLAGS) $(CXXFLAGS) $< $(TEST_HARNESS_OBJ) $(TEST_OBJ) -o $@

$(OBJ_DIR)/test_upload: $(TEST_DIR)/http/test_upload.cpp $(TEST_HARNESS_OBJ) $(TEST_OBJ)
	$(CXX) $(TEST_CPPFLAGS) $(CXXFLAGS) $< $(TEST_HARNESS_OBJ) $(TEST_OBJ) -o $@

$(OBJ_DIR)/test_cgi: $(TEST_DIR)/cgi/test_cgi.cpp $(TEST_HARNESS_OBJ) $(OBJ_DIR)/cgi/CgiHandler.o $(OBJ_DIR)/utils/Utils.o
	$(CXX) $(TEST_CPPFLAGS) $(CXXFLAGS) $< $(TEST_HARNESS_OBJ) $(OBJ_DIR)/cgi/CgiHandler.o $(OBJ_DIR)/utils/Utils.o -o $@

$(OBJ_DIR)/test_poller: $(TEST_DIR)/server/test_poller.cpp $(TEST_HARNESS_OBJ) $(OBJ_DIR)/server/Poller.o $(OBJ_DIR)/utils/Logger.o $(OBJ_DIR)/utils/Utils.o
	$(CXX) $(TEST_CPPFLAGS) $(CXXFLAGS) $< $(TEST_HARNESS_OBJ) $(OBJ_DIR)/server/Poller.o $(OBJ_DIR)/utils/Logger.o $(OBJ_DIR)/utils/Utils.o -o $@

$(OBJ_DIR)/test_connection: $(TEST_DIR)/server/test_connection.cpp $(TEST_HARNESS_OBJ) $(TEST_OBJ)
	$(CXX) $(TEST_CPPFLAGS) $(CXXFLAGS) $< $(TEST_HARNESS_OBJ) $(TEST_OBJ) -o $@

test: $(NAME) $(OBJ_DIR)/test_router $(OBJ_DIR)/test_upload $(OBJ_DIR)/test_cgi $(OBJ_DIR)/test_poller $(OBJ_DIR)/test_connection
	@VALGRIND="$(VALGRIND)" sh $(TEST_DIR)/run_tests.sh $(TEST_FLAGS) ./$(NAME) $(OBJ_DIR)

test-config: $(NAME)
	@VALGRIND="$(VALGRIND)" sh $(TEST_DIR)/run_tests.sh --suite config $(TEST_FLAGS) ./$(NAME) $(OBJ_DIR)

test-http: test-router test-upload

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

-include $(TEST_HARNESS_OBJ:%.o=%.d)

.PHONY: test test-config test-http test-router test-upload test-cgi test-server test-poller test-connection test-server-e2e test-server-valgrind test-valgrind
