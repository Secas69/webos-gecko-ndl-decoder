# Host tests for the portable NDL core. Run `make check` on Linux (or in WSL).
# SPDX-License-Identifier: AGPL-3.0-or-later
CC ?= gcc
CXX ?= g++
CFLAGS ?= -O2 -g -Wall -Wextra
CXXFLAGS ?= -O2 -g -Wall -Wextra -std=c++17
LDFLAGS ?=

BUILD := build
SRC := ../src
FAKE_SO := $(abspath $(BUILD))/libfakeNDL.so

CORE_SOURCES := $(SRC)/ndl_api.cpp $(SRC)/annexb.cpp $(SRC)/ndl_pipeline.cpp \
	$(SRC)/overlay_channel.cpp

TESTS := test_annexb test_overlay test_loader test_pipeline

.PHONY: all check clean

all: $(BUILD) $(FAKE_SO) $(addprefix $(BUILD)/,$(TESTS))

$(BUILD):
	mkdir -p $(BUILD)

$(FAKE_SO): fake_ndl.c $(SRC)/ndl_abi.h | $(BUILD)
	$(CC) $(CFLAGS) -fPIC -shared -o $@ fake_ndl.c -lpthread

HEADERS := $(SRC)/ndl_abi.h $(SRC)/ndl_api.h $(SRC)/ndl_pipeline.h \
	$(SRC)/annexb.h $(SRC)/overlay_channel.h test_harness.h

$(BUILD)/test_annexb: test_annexb.cpp $(SRC)/annexb.cpp $(HEADERS) | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_annexb.cpp $(SRC)/annexb.cpp

$(BUILD)/test_overlay: test_overlay.cpp $(SRC)/overlay_channel.cpp $(HEADERS) | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_overlay.cpp $(SRC)/overlay_channel.cpp

$(BUILD)/test_loader: test_loader.cpp $(SRC)/ndl_api.cpp $(HEADERS) | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ test_loader.cpp $(SRC)/ndl_api.cpp -ldl

$(BUILD)/test_pipeline: test_pipeline.cpp $(CORE_SOURCES) $(HEADERS) $(FAKE_SO) | $(BUILD)
	$(CXX) $(CXXFLAGS) -DFAKE_NDL_PATH='"$(FAKE_SO)"' -o $@ test_pipeline.cpp \
		$(CORE_SOURCES) -ldl -lpthread

check: all
	@set -e; for test in $(TESTS); do \
		echo "=== $$test"; \
		./$(BUILD)/$$test; \
	done
	@echo "all tests passed"

clean:
	rm -rf $(BUILD)
