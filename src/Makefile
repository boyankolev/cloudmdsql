#

UNAME := $(shell uname)

INCLUDES= -isystem .
LIBS=
CXXFLAGS= -fPIC -std=c++11
CXX=$(INCLUDES) $(CXXFLAGS)
LNKFLAGS=-static-libstdc++ -pthread
HEADERS= node.hpp types.hpp callback.hpp json.hpp utils.hpp keywords.hpp context.hpp refmap.hpp aggrmap.hpp expression.hpp statement.hpp execplan.hpp mdbql.hpp error.hpp
OBJS= types.o callback.o json.o keywords.o refmap.o aggrmap.o expression.o execplan.o statement.o parse.o
BINS= libmdbql.a mdbql

all: $(BINS)

latest: CXXFLAGS+= -DUSE_LATEST -pthread
latest: LNKFLAGS+= -pthread
latest: LIBS+= -L../SDK/lib/ -lVariant
latest: all

debug: CXXFLAGS+= -g
debug: latest

clean:
	rm -f $(OBJS) $(BINS) main.o

libmdbql.a: $(OBJS)
	ar -r libmdbql.a $(OBJS)

ifeq ($(UNAME), Darwin)
mdbql: libmdbql.a main.o
	g++ main.o libmdbql.a $(LIBS) -o mdbql
else
mdbql: libmdbql.a main.o
	g++ $(LNKFLAGS) main.o libmdbql.a $(LIBS) -o mdbql
endif

%.o: %.cpp $(HEADERS)
	g++ -c $(CXX) -o $@ $<
