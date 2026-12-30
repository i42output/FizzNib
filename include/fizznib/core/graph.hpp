// FizzNib - the graph of the links between documents
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <fizznib/core/workspace.hpp>

namespace fizznib
{
    struct link_graph
    {
        struct node { fs::path path; std::string name; std::size_t links = 0; double x = 0.0, y = 0.0; };
        std::vector<node> nodes;
        std::vector<std::pair<std::size_t, std::size_t>> edges;
    };
    link_graph make_graph(workspace const& aWorkspace, bool aUnlinked); // aUnlinked: with the documents that have no links either
    void lay_out(link_graph& aGraph, std::size_t aSteps = 150); // linked documents near each other and the rest apart: about 1 between neighbours
}
