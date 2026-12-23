// Offline metadata only. No tools are invoked and no paths in the transcript are opened.
#include "data/Json.hpp"
#include "diagnostics/Tracker.hpp"
#include <iostream>
#include <map>
int main() {
    using namespace keeb;
    Tracker tracker({});
    Json batch;
    std::map<std::string,int> counts;
    std::string line;
    while (std::getline(std::cin,line)) {
        auto event = Json::parse(line);
        auto type = event.at("type").string();
        if (type == "tool_batch") batch = event.at("calls");
        if (type != "tool_result") continue;
        auto& call = batch.array().at(event.at("index").integer());
        Call c{"", call.at("name").string(), call.at("arguments").string(), ""};
        auto action = observe(c,event.at("text").string(),event.at("success").boolean());
        tracker.record(action,[&](auto report){
            ++counts[report.category];
            std::cout << event.at("request").integer() << " " << c.name << " "
                      << report.category << " " << action.bytes << "\n";
        });
    }
    std::cout << tracker.summary() << "\n";
    for (auto [name,count] : counts) std::cout << name << " " << count << "\n";
}
