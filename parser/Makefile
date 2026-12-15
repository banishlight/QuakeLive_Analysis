CXXFLAGS ?= -std=c++20 -O2 -Wall -Wextra

all: qlparse heatmap

qlparse: main.cpp demo.hpp
	$(CXX) $(CXXFLAGS) -o $@ main.cpp

heatmap: heatmap.cpp
	$(CXX) $(CXXFLAGS) -o $@ heatmap.cpp

clean:
	rm -f qlparse heatmap
