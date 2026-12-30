// FizzNib - the graph of the links between documents
// SPDX-License-Identifier: GPL-3.0-or-later
#include <fizznib/core/graph.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace fizznib
{
    link_graph make_graph(workspace const& aWorkspace, bool aUnlinked)
    {
        std::map<fs::path, std::size_t> index;
        std::vector<link_graph::node> all;
        for (auto const& [path, d] : aWorkspace.documents()) { index[path] = all.size(); all.push_back({ path, d.display_name() }); }
        std::set<std::pair<std::size_t, std::size_t>> edges;
        for (auto const& [path, d] : aWorkspace.documents())
        {
            auto const from = index.at(path);
            auto const to = [&](fs::path const& p)
            {
                if (auto const i = index.find(p); i != index.end() && i->second != from) edges.insert(std::minmax(from, i->second));
            };
            for (auto const& l : d.content.wikiLinks) if (auto const p = aWorkspace.resolve(l.target)) to(*p);
            for (auto const& l : d.content.links)
                if (l.target.find("://") == std::string::npos) to((path.parent_path() / path_from_utf8(l.target.substr(0, l.target.find('#')))).lexically_normal());
        }
        for (auto const& [a, b] : edges) { ++all[a].links; ++all[b].links; }
        link_graph result;
        std::vector<std::size_t> moved(all.size());
        for (std::size_t i = 0; i < all.size(); ++i)
            if (aUnlinked || all[i].links != 0) { moved[i] = result.nodes.size(); result.nodes.push_back(std::move(all[i])); }
        for (auto const& [a, b] : edges) result.edges.emplace_back(moved[a], moved[b]);
        return result;
    }

    void lay_out(link_graph& g, std::size_t aSteps)
    {
        auto const n = g.nodes.size();
        // a spiral to begin with, so that it's always laid out the same
        for (std::size_t i = 0; i < n; ++i)
        {
            auto const r = std::sqrt(static_cast<double>(i) + 0.5), a = static_cast<double>(i) * 2.399963;
            g.nodes[i].x = r * std::cos(a);
            g.nodes[i].y = r * std::sin(a);
        }
        std::vector<std::pair<double, double>> move(n);
        for (std::size_t step = 0; step < aSteps; ++step)
        {
            std::fill(move.begin(), move.end(), std::pair{ 0.0, 0.0 });
            // those that are far apart don't push each other, so only the neighbouring squares are looked at
            constexpr double Reach = 3.0;
            std::map<std::pair<int, int>, std::vector<std::size_t>> squares;
            auto const square = [&](std::size_t i) { return std::pair{ static_cast<int>(std::floor(g.nodes[i].x / Reach)), static_cast<int>(std::floor(g.nodes[i].y / Reach)) }; };
            for (std::size_t i = 0; i < n; ++i) squares[square(i)].push_back(i);
            for (auto const& [at, inside] : squares)
                for (int dx = -1; dx <= 1; ++dx)
                    for (int dy = -1; dy <= 1; ++dy)
                        if (auto const other = squares.find({ at.first + dx, at.second + dy }); other != squares.end())
                            for (auto i : inside)
                                for (auto j : other->second)
                                {
                                    if (j == i) continue;
                                    auto x = g.nodes[i].x - g.nodes[j].x, y = g.nodes[i].y - g.nodes[j].y;
                                    auto d = std::hypot(x, y);
                                    if (d > Reach) continue;
                                    if (d < 0.01) { x = i < j ? 0.01 : -0.01; y = 0.0; d = 0.01; }
                                    auto const f = 1.0 / (d * d);
                                    move[i].first += x * f;
                                    move[i].second += y * f;
                                }
            for (auto const& [a, b] : g.edges)
            {
                auto const x = g.nodes[a].x - g.nodes[b].x, y = g.nodes[a].y - g.nodes[b].y;
                auto const d = std::hypot(x, y);
                move[a].first -= x * d; move[a].second -= y * d;
                move[b].first += x * d; move[b].second += y * d;
            }
            auto const most = 1.0 * (1.0 - static_cast<double>(step) / static_cast<double>(aSteps)) + 0.02;
            for (std::size_t i = 0; i < n; ++i)
            {
                // (and all of them drift to the middle)
                auto const x = move[i].first - 0.03 * g.nodes[i].x, y = move[i].second - 0.03 * g.nodes[i].y;
                auto const d = std::hypot(x, y);
                auto const scale = d > most ? most / d : 1.0;
                g.nodes[i].x += x * scale;
                g.nodes[i].y += y * scale;
            }
        }
    }
}
