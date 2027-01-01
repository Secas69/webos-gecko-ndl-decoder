# ndl_demo: standalone NDL video probe.
# SPDX-License-Identifier: AGPL-3.0-or-later
CXX ?= g++
CXXFLAGS ?= -O2 -g -Wall -Wextra -std=c++17
EXTRA ?=
LDLIBS ?= -ldl -lpthread
SRC := ../../src

SOURCES := ndl_demo.cpp $(SRC)/ndl_api.cpp $(SRC)/ndl_pipeline.cpp \
	$(SRC)/annexb.cpp $(SRC)/overlay_channel.cpp

ndl_demo: $(SOURCES)
	$(CXX) $(CXXFLAGS) $(EXTRA) -I$(SRC) -o $@ $(SOURCES) $(LDLIBS)

.PHONY: clean
clean:
	rm -f ndl_demo
