CXX      ?= g++
CXXFLAGS ?= -O2 -Wall -Wextra -pthread -Isrc
CXX11    := -std=c++11
CXX14    := -std=c++14

BIN := bin
TESTS := $(BIN)/test_bq $(BIN)/test_bq1p1c $(BIN)/test_uq1p1c $(BIN)/test_cp

.PHONY: all clean test
all: $(TESTS)

$(BIN):
	mkdir -p $(BIN)

$(BIN)/test_bq: tests/test_BoundedQueue.cpp src/BoundedQueue.h src/BoundedQueue_impl.h | $(BIN)
	$(CXX) $(CXX11) $(CXXFLAGS) $< -o $@

$(BIN)/test_bq1p1c: tests/test_BoundedQueue1p1c.cpp src/BoundedQueue1p1c.h src/BoundedQueue1p1c_impl.h | $(BIN)
	$(CXX) $(CXX11) $(CXXFLAGS) $< -o $@

$(BIN)/test_uq1p1c: tests/test_UnboundedQueue1p1c.cpp src/UnboundedQueue1p1c.h src/UnboundedQueue1p1c_impl.h | $(BIN)
	$(CXX) $(CXX11) $(CXXFLAGS) $< -o $@

$(BIN)/test_cp: tests/test_ConnectionPool.cpp src/Connection.h src/ConnectionPool_Impl.h | $(BIN)
	$(CXX) $(CXX14) $(CXXFLAGS) $< -o $@

test: all
	@for t in $(TESTS); do echo "==> Running $$t"; $$t || exit 1; done

clean:
	rm -rf $(BIN)
