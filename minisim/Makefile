.SUFFIXES:
.PHONY: all clean test test-run


# Some features require libraries which may or may not be present and
# must be enabled explictly.
-include $(LIB_DEP) $(TEST_DEP) Makefile.local

PARQUET ?= 0
ifneq (${PARQUET},0)
CFLAGS_PARQUET = $(shell pkg-config --cflags parquet) -DSUPPORT_PARQUET
LIBS_PARQUET   = $(shell pkg-config --libs parquet)
else
CFLAGS_PARQUET =
LIBS_PARQUET   =
endif

# ----------------------------------------------------------------
CXX           = g++
CXXFLAGS      = -Wall -g -O2 -std=c++20 -I.. -Ivendored $(CFLAGS_PARQUET)
LDFLAGS       = $(LIBS_PARQUET)
CXXFLAGS_TEST = $(CXXFLAGS) -I. $(shell pkg-config --cflags gtest_main)
LDFLAGS_TEST  = $(LDFLAGS) $(shell pkg-config --libs gtest_main)
LIB_SRC = \
	simulation.cpp			\
	sim-threading.cpp		\
	sim-data.cpp			\
	sim-json.cpp			\
	sim-output.cpp			\
	arbitrageur.cpp
VENDORED_SRC = \
	simdjson.cpp
TEST_SRC = \
	test/test.cpp			\
	test/test_stableswap.cpp	\
	test/test_arbitrageur.cpp

LIB_OBJ  = \
	$(patsubst %,      build/%.o,      $(LIB_SRC))	\
	$(patsubst %,      build/%.o,      $(VENDORED_SRC))
TEST_OBJ = $(patsubst test/%, build/test/%.o, $(TEST_SRC))

# Compiler-generated dependency files (one per object).
LIB_DEP  = $(LIB_OBJ:.cpp.o=.cpp.d)
TEST_DEP = $(TEST_OBJ:.cpp.o=.cpp.d)


all: minisim minisim-make-mmap
clean:
	rm -fv  *.a minisim
	rm -rfv build/*
## ----------------------------------------------------------------
## Main executable

minisim: libminisim.a build/minisim.cpp.o
	$(CXX) $(CXXFLAGS) build/$@.cpp.o libminisim.a $(LDFLAGS) -o $@
minisim-make-mmap: libminisim.a build/minisim-make-mmap.cpp.o
	$(CXX) $(CXXFLAGS) build/$@.cpp.o libminisim.a $(LDFLAGS) -o $@
libminisim.a: ${LIB_OBJ}
	ar crs $@ $+
# -MMD writes precise header deps to *.cpp.d
build/%.cpp.o: %.cpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) -MMD -c $< -o $@
build/%.cpp.o: vendored/%.cpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) -MMD -c $< -o $@


## ----------------------------------------------------------------
## Tests

test: test/test
	./test/test
test-run: minisim
	bash test-data/run.sh

test/test: $(TEST_OBJ) libminisim.a
	$(CXX) $(CXXFLAGS_TEST) $(TEST_OBJ) libminisim.a -o $@ $(LDFLAGS_TEST)
build/test/%.cpp.o: test/%.cpp
	mkdir -p build/test
	$(CXX) $(CXXFLAGS_TEST) -MMD -c $< -o $@

## ----------------------------------------------------------------
## Auto-generated header dependencies
-include $(LIB_DEP) $(TEST_DEP) build/minisim.cpp.d
