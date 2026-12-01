CXX ?= g++
AR ?= ar
CXXFLAGS ?= -std=c++17 -Wall -Wextra -Wpedantic -O2
CPPFLAGS := -Iinclude

ifeq ($(OS),Windows_NT)
	EXE_EXT := .exe
	CURL_LIBS ?= -lcurl
	TEST_EXTRA_LIBS ?= -lws2_32
else
	EXE_EXT :=
	CURL_LIBS ?= -lcurl -pthread
	TEST_EXTRA_LIBS ?=
endif

BUILD_DIR := build
OBJ_DIR := $(BUILD_DIR)/obj
LIB_TARGET := $(BUILD_DIR)/libhttp_client.a
TEST_TARGET := $(BUILD_DIR)/test_http_client$(EXE_EXT)

SRCS := \
	src/HttpHeaders.cpp \
	src/HttpRequest.cpp \
	src/HttpResponse.cpp \
	src/HttpClient.cpp

OBJS := $(patsubst src/%.cpp,$(OBJ_DIR)/%.o,$(SRCS))

EXAMPLE_SRCS := \
	examples/get_and_post.cpp \
	examples/async_request.cpp

EXAMPLE_BINS := $(patsubst examples/%.cpp,$(BUILD_DIR)/examples/%$(EXE_EXT),$(EXAMPLE_SRCS))

.PHONY: all test examples clean

all: $(LIB_TARGET)

$(LIB_TARGET): $(OBJS)
	@mkdir -p $(dir $@)
	$(AR) rcs $@ $^

$(OBJ_DIR)/%.o: src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

$(TEST_TARGET): tests/test_http_client.cpp $(LIB_TARGET)
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< $(LIB_TARGET) $(CURL_LIBS) $(TEST_EXTRA_LIBS) -o $@

$(BUILD_DIR)/examples/%$(EXE_EXT): examples/%.cpp $(LIB_TARGET)
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< $(LIB_TARGET) $(CURL_LIBS) -o $@

test: $(TEST_TARGET)
	./$(TEST_TARGET)

examples: $(EXAMPLE_BINS)

clean:
	rm -rf $(BUILD_DIR)
