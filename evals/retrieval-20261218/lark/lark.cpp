#include <iostream>
#include <string>

struct Invoice {
    int id;
    int cents;
};

std::string export_lark(const Invoice& invoice) {
    // TODO support Lark records
    return {};
}

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "Usage: lark id cents\n";
        return 2;
    }
    std::cout << export_lark({std::stoi(argv[1]), std::stoi(argv[2])});
}
