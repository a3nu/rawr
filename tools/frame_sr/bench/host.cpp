// Linux runner for the benchmark core. Software GL results check correctness
// only; they say nothing about phone speed.
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>

#include "FreezeBench.h"

int main(int argc, char** argv) {
    rawrcam::bench::Options options;
    std::string log;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--full") options.full = true;
        else if (a == "--no-cpu") options.cpu = false;
        else if (a == "--samples" && i + 1 < argc) options.samples = std::stoi(argv[++i]);
        else if (a == "--log" && i + 1 < argc) log = argv[++i];
        else {
            std::cerr << "bench [--full] [--no-cpu] [--samples N] [--log FILE]\n";
            return 2;
        }
    }
    std::ofstream file;
    if (!log.empty()) file.open(log);
    options.record = [&](const std::string& line) {
        if (file) file << line << std::endl;
    };
    options.say = [](const std::string& line) { std::cout << line << std::endl; };
    std::string summary;
    return rawrcam::bench::run(options, summary) ? 0 : 1;
}
