TEST_DIR			:=	tests
TEST_OBJ			:=	$(filter-out $(OBJ_DIR)/main.o, $(OBJ))
TEST_HARNESS_OBJ	:=	$(OBJ_DIR)/tests/common/TestHarness.o
TEST_CPPFLAGS		:=	-I$(INC_DIR) -I$(TEST_DIR)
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
	@VALGRIND="$(VALGRIND)" sh $(TEST_DIR)/run_tests.sh ./$(NAME) $(OBJ_DIR)

test-config: $(NAME)
	@RUNNER="$(VALGRIND)" sh $(TEST_DIR)/config/test_config.sh ./$(NAME)
	@printf '\n'

test-http: test-router test-upload

test-router: $(OBJ_DIR)/test_router
	@$(VALGRIND) ./$(OBJ_DIR)/test_router
	@printf '\n'

test-upload: $(OBJ_DIR)/test_upload
	@$(VALGRIND) ./$(OBJ_DIR)/test_upload
	@printf '\n'

test-cgi: $(OBJ_DIR)/test_cgi
	@$(VALGRIND) --child-silent-after-fork=yes ./$(OBJ_DIR)/test_cgi
	@printf '\n'

test-server: test-poller test-connection test-server-e2e

test-poller: $(OBJ_DIR)/test_poller
	@$(VALGRIND) ./$(OBJ_DIR)/test_poller
	@printf '\n'

test-connection: $(OBJ_DIR)/test_connection
	@$(VALGRIND) ./$(OBJ_DIR)/test_connection
	@printf '\n'

test-server-e2e: $(NAME)
	@python3 $(TEST_DIR)/server/test_server.py ./$(NAME)
	@printf '\n'

test-server-valgrind: $(NAME)
	@python3 $(TEST_DIR)/server/test_server.py --valgrind ./$(NAME)
	@printf '\n'

test-valgrind: test-server-valgrind

-include $(TEST_HARNESS_OBJ:%.o=%.d)

.PHONY: test test-config test-http test-router test-upload test-cgi test-server test-poller test-connection test-server-e2e test-server-valgrind test-valgrind
