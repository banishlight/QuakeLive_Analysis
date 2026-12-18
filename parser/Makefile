CXXFLAGS ?= -std=c++20 -O2 -Wall -Wextra

all: qlparse heatmap qlmerge

qlparse: main.cpp match.hpp demo.hpp
	$(CXX) $(CXXFLAGS) -o $@ main.cpp

heatmap: heatmap.cpp
	$(CXX) $(CXXFLAGS) -o $@ heatmap.cpp

qlmerge: qlmerge.cpp match.hpp demo.hpp
	$(CXX) $(CXXFLAGS) -o $@ qlmerge.cpp

clean:
	rm -f qlparse heatmap qlmerge
