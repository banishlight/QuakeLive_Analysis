// heatmap: top-down map of where each duelist took damage and died, drawn from qlparse's JSON.
// Usage: heatmap <stats.json> <out.svg>
#include <cmath>
#include <format>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>

int main(int argc, char** argv) {
    if (argc < 3) return std::cerr << "usage: heatmap <stats.json> <out.svg>\n", 1;
    auto d = nlohmann::json::parse(std::ifstream(argv[1]));

    // Fit everywhere the players went (position samples are [t, x, y, z]) into a 1000 pixel wide picture.
    double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
    for (auto& [c, trail] : d["positions"].items())
        for (auto& p : trail) x0 = std::min<double>(x0, p[1]), x1 = std::max<double>(x1, p[1]),
                              y0 = std::min<double>(y0, p[2]), y1 = std::max<double>(y1, p[2]);
    double pad = 150, scale = 1000 / (x1 - x0 + 2 * pad), height = (y1 - y0 + 2 * pad) * scale;
    auto X = [&](double x) { return (x - x0 + pad) * scale; };
    auto Y = [&](double y) { return (y1 - y + pad) * scale; };  // north up

    std::ofstream svg(argv[2]);
    svg << std::format(R"(<svg xmlns="http://www.w3.org/2000/svg" width="1000" height="{:.0f}" font-family="sans-serif">)"
                       R"(<rect width="100%" height="100%" fill="white"/><filter id="heat"><feGaussianBlur stdDeviation="6"/></filter>)"
                       R"(<g fill="#ddd">)", height);
    for (auto& [c, trail] : d["positions"].items())
        for (auto& p : trail) svg << std::format(R"(<circle cx="{:.0f}" cy="{:.0f}" r="1.5"/>)", X(p[1]), Y(p[2]));
    svg << "</g>";

    const char* colors[] = {"#d1495b", "#2e86de"};
    for (size_t i = 0; i < d["players"].size(); i++) {
        auto& player = d["players"][i];
        const char* color = colors[i % 2];
        svg << std::format(R"x(<g fill="{}" fill-opacity="0.35" filter="url(#heat)">)x", color);
        for (auto& hit : d["damage"])
            if (hit["target"] == player["client"] && !hit["pos"].is_null())
                svg << std::format(R"(<circle cx="{:.0f}" cy="{:.0f}" r="{:.0f}"/>)", X(hit["pos"][0]), Y(hit["pos"][1]),
                                   4 + 1.5 * std::sqrt(hit["amount"].is_null() ? 20.0 : double(hit["amount"])));
        svg << std::format(R"(</g><g stroke="{}" stroke-width="3">)", color);
        for (auto& f : d["frags"])
            if (f["victim"] == player["client"])
                svg << std::format(R"(<path d="M{:.0f} {:.0f}l12 12m0 -12l-12 12"/>)", X(f["pos"][0]) - 6, Y(f["pos"][1]) - 6);
        svg << std::format(R"(</g><text x="16" y="{}" fill="{}" font-size="18">● {} took damage   × died</text>)",
                           30 + 26 * i, color, player["name"].get<std::string>());
    }
    svg << std::format(R"(<text x="16" y="{:.0f}" fill="#666">{}, top-down. Grey: where the players went.</text></svg>)",
                       height - 16, d["demo"]["map"].get<std::string>());
}
