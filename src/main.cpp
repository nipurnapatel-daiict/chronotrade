#include <iostream>
#include <fstream>
#include <vector>
#include <string>
#include "tick.hpp"

int main(int argc, char* argv[]) {
    std::string data_path = (argc > 1) ? argv[1] : "data/historical_ticks.bin";

    std::ifstream in(data_path, std::ios::binary | std::ios::ate);
    if (!in) {
        std::cerr << "Error: Could not open " << data_path << "\n";
        return 1;
    }

    std::streamsize file_size = in.tellg();
    in.seekg(0, std::ios::beg);

    if (file_size % sizeof(chronotrade::Tick) != 0) {
        std::cerr << "Error: Corrupted binary file size.\n";
        return 1;
    }

    size_t num_ticks = static_cast<size_t>(file_size) / sizeof(chronotrade::Tick);
    std::vector<chronotrade::Tick> ticks(num_ticks);

    if (!in.read(reinterpret_cast<char*>(ticks.data()), file_size)) {
        std::cerr << "Error: Failed reading binary data.\n";
        return 1;
    }

    std::cout << "Loaded " << ticks.size() << " ticks (" << sizeof(chronotrade::Tick) << " bytes each).\n";
    for (size_t i = 0; i < 3 && i < ticks.size(); ++i) {
        std::cout << "Tick #" << ticks[i].order_id
                  << " | Side: " << ticks[i].side
                  << " | Price: " << ticks[i].price
                  << " | Qty: " << ticks[i].quantity << "\n";
    }

    return 0;
}
