#include "nabu/nabu.hpp"
#include "utils/build_timer.hpp"
#include "utils/hash.hpp"
#include "utils/json.hpp"
#include "benchmarks/google/measure.hpp"
#include "common.hpp"
#include "paper.hpp"
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <sys/resource.h>

using nlohmann::json;
using Key = std::string_view;
using Index = nabu::Nabu<Key>;
inline const char* input_path() {
    const char* path = std::getenv("NABU_GOOGLE_KEYS");
    if (!path || !*path) throw std::invalid_argument("set NABU_GOOGLE_KEYS to the input key file");
    return path;
}

struct Arguments {
    std::string mode = "mixed";
    uint64_t seed = 1, passes = 5;
    size_t limit = SIZE_MAX;
    bool check_only = false;
    Arguments(int argc, char** argv) {
        for (int i = 1; i < argc; ++i) {
            const std::string option = argv[i];
            if (option == "--check-only") { check_only = true; continue; }
            if (++i == argc) throw std::invalid_argument("missing option value");
            const std::string value = argv[i];
            if (option == "--mode") mode = value;
            else if (option == "--seed") seed = std::stoull(value);
            else if (option == "--passes") passes = std::stoull(value);
            else if (option == "--limit") limit = std::stoull(value);
            else if (option == "--dataset" && value == "google-2gram-zipfian-32") {}
            else if (option == "--threads" && value == "1") {}
            else if (option == "--load" && value == "0.95") {}
            else if (option == "--margin" && value == "4") {}
            else if (option == "--levels" && value == "4") {}
            else throw std::invalid_argument("unsupported option " + option + " " + value);
        }
        if (mode != "mixed" && mode != "memory") throw std::invalid_argument("invalid mode");
        if (!passes || !limit) throw std::invalid_argument("empty measurement");
    }
};

uint64_t rss_kb(const std::string& field) {
    std::ifstream file("/proc/self/status");
    std::string key, rest;
    while (file >> key) {
        if (key == field + ":") { uint64_t value; file >> value; return value; }
        std::getline(file, rest);
    }
    throw std::runtime_error("missing RSS field");
}

struct Loaded {
    std::vector<std::string> keys;
    std::vector<std::vector<Key>> sets;
    std::vector<uint8_t> labels;
    std::mt19937_64 rng;
    uint64_t count = 0;

    explicit Loaded(const Arguments& arguments) : rng(arguments.seed ^ UINT64_C(0x9e3779b97f4a7c15)) {
        const int descriptor = open(input_path(), O_RDONLY);
        struct stat information{};
        if (descriptor < 0 || fstat(descriptor, &information)) throw std::runtime_error("cannot open dataset");
        const char* file = static_cast<const char*>(mmap(nullptr, information.st_size, PROT_READ, MAP_PRIVATE, descriptor, 0));
        if (file == MAP_FAILED) throw std::runtime_error("dataset mapping failed");
         
        for (const char* begin = file; begin < file + information.st_size && keys.size() < arguments.limit;) {
            const char* newline = static_cast<const char*>(std::memchr(begin, '\n', file + information.st_size - begin));
            const char* end = newline ? newline : file + information.st_size;
            const char* trimmed = end > begin && end[-1] == '\r' ? end - 1 : end;
            keys.emplace_back(begin, size_t(trimmed - begin));
            begin = end + 1;
        }
        munmap(const_cast<char*>(file), information.st_size);
        close(descriptor);
        count = keys.size();
        if (count > UINT32_MAX) throw std::runtime_error("paper query indices are 32-bit");
        std::vector<uint32_t> permutation(count);
        std::iota(permutation.begin(), permutation.end(), 0);
        std::shuffle(permutation.begin(), permutation.end(), rng);
        labels.resize(count);
        sets.resize(32);
        const auto counts=zipf_profile::sizes(count);
        size_t at=0;
        for(size_t c=0;c<32;++c)for(uint64_t j=0;j<counts[c];++j) {
            const auto position=permutation[at++];labels[position]=uint8_t(c);
            sets[c].push_back(keys[position]);
        }
    }
};

struct StreamIndex {
    const Index& index;
    uint32_t lookup(Key key) const { return index.lookup(key); }
};

struct NativeVirtualLookup final : VirtualLookup {
 const Index& index;
 explicit NativeVirtualLookup(const Index& value): index(value) {}
 uint32_t lookup(const std::string& key) const override { return index.lookup(Key(key)); }
};

json build_result(const std::vector<std::vector<Key>>& sets, const Index& index,
                  const nabu::BuildReport& report, const Arguments& arguments,
                  uint64_t build_ns, uint64_t input_rss, uint64_t peak_rss) {
    uint64_t count = 0, errors = 0;
    std::vector<uint64_t> sizes;
    for (size_t label = 0; label < sets.size(); ++label) {
        sizes.push_back(sets[label].size());
        count += sets[label].size();
        for (Key key : sets[label]) errors += index.lookup(key) != label;
    }
    if (errors) throw std::runtime_error("known-key classification error");
    json result = {
        {"config", {{"algorithm", "nabu"}, {"dataset", "google-2gram-zipfian-32"},
                    {"seed", arguments.seed}, {"mode", arguments.mode}, {"passes", arguments.passes},
                    {"classes", 32}, {"class_distribution", "zipfian"}, {"zipf_nominal_alpha", 1.5}, {"cpu", 6}, {"threads", 1}, {"load", .95}, {"last_load", .80},
                    {"margin", 4}, {"levels", 4}, {"max_len", 12}, {"check_only", arguments.check_only},
                    {"kernel", Index::kernel_name()}, {"key_type", "variable-length string_view"},
                    {"labels", "seeded shuffled file indices, keysweep Zipfian class proportions scaled by largest remainders"}}},
        {"key_count", count}, {"set_sizes", sizes}, {"dataset_path", input_path()},
        {"h0", report.h0}, {"average_code_length", report.avg_len},
        {"max_code_length", index.max_code_length()}, {"plane_bits", index.plane_bits()},
        {"code_seeds", report.code_seeds},
        {"metric", {{"validated_keys", {count}}, {"classification_errors", {errors}},
                    {"build_ns", {build_ns}}, {"build_ms", {build_ns / 1e6}},
                    {"table_bytes", {index.table_bytes()}}, {"overflow_bytes", {index.overflow_bytes()}},
                    {"metadata_bytes", {index.metadata_bytes()}},
                    {"bits_per_key", {8.0 * (index.table_bytes() + index.overflow_bytes()) / count}},
                    {"bits_per_key_total", {8.0 * index.space_bytes() / count}},
                    {"first_level_hit", {100 * (1.0 - double(report.levels[0].bumped) / count)}},
                    {"fallback_keys", {report.fallback}}, {"input_rss_kb", {input_rss}}, {"peak_rss_kb", {peak_rss}}}},
        {"levels", json::array()}
    };
    for (const auto& level : report.levels)
        result["levels"].push_back({{"keys", level.keys}, {"lines", level.lines}, {"bumped", level.bumped},
                                    {"bits", level.bits}, {"stored_bits", level.stored_bits}, {"solves", level.solves}});
    return result;
}

int main(int argc, char** argv) {
    try {
        const Arguments arguments(argc, argv);
        bb::pin(6);
        std::string governor;
        std::ifstream("/sys/devices/system/cpu/cpu6/cpufreq/scaling_governor") >> governor;
        if (!arguments.check_only && governor != "performance") throw std::runtime_error("performance governor required");
        nabu::Options options;
        nabu::BuildReport report;
        if (arguments.mode == "memory") {
             
            const auto input = bb::load(32, arguments.seed, arguments.limit);
            const auto input_rss = rss_kb("VmRSS");
            lookup::BuildTimer timer;
            timer.restart();
            const Index index(input.sets, arguments.seed, options, &report);
            timer.lap("build");
            const auto peak_rss = rss_kb("VmHWM");
            const auto result = build_result(input.sets, index, report, arguments, timer.total(), input_rss, peak_rss);
            std::cout << "RESULT_JSON " << result.dump() << '\n';
            return 0;
        }
        Loaded input(arguments);
        const auto input_rss = rss_kb("VmRSS");
        lookup::BuildTimer timer;
        timer.restart();
        const Index index(input.sets, arguments.seed, options, &report);
        timer.lap("build");
        const auto peak_rss = rss_kb("VmHWM");
        auto result = build_result(input.sets, index, report, arguments, timer.total(), input_rss, peak_rss);
        if (arguments.check_only) {
            std::cout << "RESULT_JSON " << result.dump() << '\n';
            return 0;
        }
        std::vector<uint32_t> picks(input.count);
        uint64_t expected = 0, bytes = 0, stream_hash = 0;
        for (auto& position : picks) {
            position = uint32_t(input.rng() % input.count);
            expected += input.labels[position];
            bytes += input.keys[position].size();
            stream_hash = lookup::mix64(stream_hash ^ position);
        }
        std::string buffer;
        buffer.reserve(bytes);
        std::vector<Key> queries;
        queries.reserve(input.count);
        for (auto position : picks) {
            const size_t offset = buffer.size();
            buffer.append(input.keys[position]);
            queries.emplace_back(buffer.data() + offset, input.keys[position].size());
        }
        StreamIndex stream{index};
        const auto timed = lookup::measure(stream, queries, arguments.passes, expected);
        auto& metrics = result["metric"];
        metrics["operations"] = {timed.operations};
        metrics["elapsed_ns"] = {timed.elapsed_ns};
        metrics["checksum"] = {timed.checksum};
        metrics["lookup_mops"] = {1000.0 * timed.operations / timed.elapsed_ns};
        metrics["ns_per_lookup"] = {double(timed.elapsed_ns) / timed.operations};
        result["expected_checksum"] = expected * arguments.passes;
        result["query_stream_hash"] = std::to_string(stream_hash);
        result["query_count"] = input.count;
        result["query_bytes"] = bytes;
        result["query_timing"]={{"start_monotonic_ns",timed.start_monotonic_ns},{"stop_monotonic_ns",timed.stop_monotonic_ns}};
        result["config"]["stream_query"] = "N uniform modulo picks from the class-assignment RNG; bytes packed in query order";

        const size_t paper_count = arguments.limit == SIZE_MAX ? size_t(1) << 25 : std::min(input.count, size_t(1) << 25);
        std::vector<uint32_t> order(paper_count);
        std::mt19937_64 order_rng(123456);
        uint64_t paper_expected = 0, paper_hash = 0;
        for (auto& position : order) {
            position = uint32_t(order_rng() % input.count);
            paper_expected += input.labels[position];
            paper_hash = lookup::mix64(paper_hash ^ position);
        }
        const NativeVirtualLookup virtual_lookup(index);
        const auto paper_timed = measure_paper(virtual_lookup, input.keys, order, arguments.passes, paper_expected);
        metrics["paper_operations"] = {paper_timed.operations};
        metrics["paper_elapsed_ns"] = {paper_timed.elapsed_ns};
        metrics["paper_checksum"] = {paper_timed.checksum};
        metrics["paper_lookup_mops"] = {1000.0 * paper_timed.operations / paper_timed.elapsed_ns};
        metrics["paper_ns_per_lookup"] = {double(paper_timed.elapsed_ns) / paper_timed.operations};
        result["paper_expected_checksum"] = paper_expected * arguments.passes;
        result["paper_query_count"] = paper_count;
        result["paper_query_stream_hash"] = std::to_string(paper_hash);
        result["config"]["paper_query"] = "2^25 fixed mt19937_64(123456) indices; vector<string> lookup through an opaque virtual interface";
        result["config"]["warmup_passes"] = 2;
        std::cout << "RESULT_JSON " << result.dump() << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
