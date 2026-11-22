#include "google.hpp"
#include "baselines/string_index.hpp"
#include <iostream>

int main(int argc,char** argv) {
  try {
    using namespace google_bench;
    const Arguments args(argc,argv);
    bb::pin(6);
    std::string governor;
    std::ifstream("/sys/devices/system/cpu/cpu6/cpufreq/scaling_governor")>>governor;
    if(!args.check_only && governor!="performance")throw std::runtime_error("performance governor required");
    Input input(args);
    const auto start=std::chrono::steady_clock::now();
    NativeIndex index(input,args.seed);
    const auto build_ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();
    uint64_t errors=0;
    std::vector<uint64_t> sizes;
    for(size_t label=0;label<input.sets.size();++label) {
      sizes.push_back(input.sets[label].size());
      for(auto key:input.sets[label])errors+=index.lookup(key)!=label;
    }
    if(errors)throw std::runtime_error("known-key classification error: "+std::to_string(errors));
    const auto bytes=index.bytes();
    nlohmann::json result={
      {"config",{{"algorithm",METHOD_ID},{"dataset","google-2gram-zipfian-32"},{"mode",args.mode},
                 {"seed",args.seed},{"passes",args.passes},{"cpu",6},{"threads",1},{"classes",32},
                 {"class_distribution","zipfian"},{"zipf_nominal_alpha",1.5},{"class_profile","keysweep-zipfian-5-26-scaled"},{"key_type","variable-length string_view"},{"value_bits",5},{"warmup_passes",2},
                 {"stream_query","N uniform modulo picks from the class-assignment RNG; bytes packed in query order"}}},
      {"key_count",input.keys.size()},{"set_sizes",sizes},{"dataset_path",input_path()},
      {"metric",{{"validated_keys",{input.keys.size()}},{"classification_errors",{errors}},
                 {"build_ns",{build_ns}},{"table_bytes",{bytes}},{"overflow_bytes",{0}},
                 {"bits_per_key",{8.0*bytes/input.keys.size()}},{"peak_rss_kb",{rss_kb("VmHWM")}}}}
    };
    result["adapter"]=index.details();
    if(!args.check_only && args.mode=="mixed") {
      Queries queries(input);
      const auto timed=lookup::measure(index,queries.keys,args.passes,queries.expected);
      auto& m=result["metric"];
      m["operations"]={timed.operations};m["elapsed_ns"]={timed.elapsed_ns};m["checksum"]={timed.checksum};
      m["lookup_mops"]={1000.0*timed.operations/timed.elapsed_ns};
      m["ns_per_lookup"]={double(timed.elapsed_ns)/timed.operations};
      result["expected_checksum"]=queries.expected*args.passes;
      result["query_stream_hash"]=std::to_string(queries.fingerprint);
      result["query_count"]=queries.keys.size();result["query_bytes"]=queries.buffer.size();
      result["query_timing"]={{"start_monotonic_ns",timed.start_monotonic_ns},{"stop_monotonic_ns",timed.stop_monotonic_ns}};
    }
    std::cout<<"RESULT_JSON "<<result.dump()<<'\n';
  }catch(const std::exception& error) {
    std::cerr<<error.what()<<'\n';return 1;
  }
}
