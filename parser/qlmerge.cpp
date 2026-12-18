// qlmerge: checks that demos are of one game and writes a .qlm naming them, which the viewer shows as one match.
// Usage: qlmerge <out.qlm> <demo> <demo>...
#include "match.hpp"
#include <set>

int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    if (argc < 4 || !std::string(argv[1]).ends_with(".qlm")) return std::cerr << "usage: qlmerge <out.qlm> <demo> <demo>...\n", 1;
    std::set<std::string> full;  // players whose own state the merged record holds
    try {
        Match m = loadDemo(argv[2]);
        for (int i = 3; i < argc; i++) m = merge(std::move(m), loadDemo(argv[i]));
        for (auto& f : m.frames) for (auto& [c, p] : f.ps) full.insert(stripColors(info(m.cs[CS_PLAYERS + c], "n")));
    } catch (const std::exception& e) { return std::cerr << e.what() << "\n", 1; }
    std::ofstream out(argv[1]);
    out << "# Quake Live match: demos of one game, shown together\n";
    for (int i = 2; i < argc; i++) out << "demo = " << fs::proximate(argv[i], fs::absolute(argv[1]).parent_path()).string() << "\n";
    std::cerr << "full state for:";
    for (auto& n : full) std::cerr << " " << n;
    std::cerr << "\n";
}
