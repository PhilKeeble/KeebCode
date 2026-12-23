#include <iomanip>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "Usage: invoice amount\n";
        return 2;
    }
    double amount = std::stod(argv[1]);
    std::cout << "Total: " << std::fixed << std::setprecision(2) << amount << '\n';
}
