CXXFLAGS ?= -std=c++20 -O2 -Wall -Wextra

viewer: main.cpp bsp.hpp link.hpp panel.hpp ../parser/demo.hpp ../parser/match.hpp
	$(CXX) $(CXXFLAGS) -I../parser -o $@ main.cpp $(shell pkg-config --cflags --libs raylib)

clean:
	rm -f viewer
