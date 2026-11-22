# Nabu

Nabu is a static retrieval structure for exact multiclass lookup on a known key
set. It compresses class labels with variable-length codes and stores the
solution variables and retention threshold for a lookup in a 64-byte line.
Keys outside the construction set have unspecified results. Membership checks
belong to the application.

This repository contains the implementation, its ablations and benchmark
programs. The comparison methods are Othello, Ribbon,
BuRR, VL-BuRR, AutoCSF and STEM2.

## Layout

```text
include/nabu/          Nabu implementation and ablations
baselines/            One directory per comparison method
candidates/           Included third-party algorithm and library sources
benchmarks/synthetic/ Integer-key experiment drivers
benchmarks/google/    String-key experiment drivers and workload preparation
datasets/             Fixed class-size profiles
utils/                Shared measurement helpers and experiment launcher
```

Each method directory under `baselines/` contains its integer-key and
string-key adapters. The required third-party implementations are included in
`candidates/`. Synthetic executables are placed in `build/benchmarks/synthetic/`;
string-key executables are placed in `build/benchmarks/google/`.

## Build

Requirements: Linux on x86-64, GCC 13 or a compatible C++23 compiler, CMake 3.20
or newer, Python 3 and OpenSSL development headers. The benchmark targets use
`-Ofast -march=native -DNDEBUG`. Nabu selects its AVX-512 kernel when the
required instructions are enabled; a portable implementation is also available.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
```

The build uses the included source files directly. OpenSSL development
headers and libraries must be installed on the system.

For a build containing only Nabu and its ablations:

```sh
cmake -S . -B build -DNABU_BUILD_BASELINES=OFF
cmake --build build -j4
```

## API

```cpp
#include <nabu/nabu.hpp>

int main() {
    nabu::Sets classes = {{11, 22}, {33, 44}};
    nabu::Options options;
    options.threads = 1;
    nabu::Nabu<> index(classes, 1, options);
    return index.lookup(33) == 1 ? 0 : 1;
}
```

The implementation accepts integer keys, fixed-size byte arrays, strings and
string views. Input key storage is needed during construction. String views
must refer to valid bytes for every lookup. The constructed index supports
concurrent read-only queries.

The options are `load=0.95`, `last_load=0.80`, `levels=4`, `margin=4`,
`max_len=12` and `threads=1`. Set `verify=true` to check all known keys after
construction.

## Synthetic experiments

Dataset names use `distribution-log2_classes-log2_keys`. For example,
`zipfian-5-22` selects 32 classes and approximately 2^22 keys. Exact class
sizes are defined in `datasets/` and emitted in each result. Query keys are
sampled uniformly with replacement from the known key set.

```sh
python3 utils/run_experiment.py --algorithm nabu --dataset zipfian-5-22 --cpu 0 --passes 128
python3 utils/run_experiment.py --algorithm ribbon --dataset zipfian-5-22 --cpu 0 --mode build
python3 utils/run_experiment.py --algorithm burr --dataset zipfian-5-22 --cpu 0 --mode build
python3 utils/run_experiment.py --algorithm vl-burr --dataset zipfian-5-22 --cpu 0 --passes 64
python3 utils/run_experiment.py --algorithm autocsf --dataset zipfian-5-22 --cpu 0 --passes 64
python3 utils/run_experiment.py --algorithm othello --dataset zipfian-5-22 --cpu 0 --passes 64
python3 utils/run_experiment.py --algorithm stem2 --dataset zipfian-5-22 --cpu 0 --passes 64
```

Choose an allowed CPU and use the performance governor for timed measurements.
Run one performance experiment at a time on an otherwise idle machine. Select
enough query passes for at least five seconds of measured work. The drivers
validate every known key before query timing and use two warmup passes.
`--check-only` validates the implementation without query timing and does not
require the performance governor.

The key-count sweep uses 2^18, 2^20, 2^22, 2^24, 2^26 and 2^28 keys with 32
classes. The class-count sweep uses 2, 4, 8, 16, 32, 64 and 128 classes at
approximately 2^22 keys. Use seeds 1, 2 and 3. The largest STEM2 configurations
can require more memory than a typical workstation provides.

Each program writes a `RESULT_JSON` record. The Python launcher saves it under
`build/runs/`; `--output-dir` selects another output directory. Metrics use
arrays, including single observations. Space is reported both with and without
fixed metadata. Construction time excludes input generation and correctness
checking. Baseline construction retains its native input conversion and
query-ready data-plane export.

## Ablations

For Nabu, `--variant` selects `full`, `per-plane`, `scalar`, `no-t`,
`equal-width` or `unbounded`:

```sh
python3 utils/run_experiment.py --algorithm nabu --variant per-plane --dataset zipfian-5-22 --cpu 0 --mode build
python3 utils/run_experiment.py --algorithm nabu --variant scalar --dataset zipfian-5-22 --cpu 0 --passes 128
```

The Nabu driver also accepts `--levels`, `--load`, `--last-load`, `--margin`,
`--max-len` and `--build-threads`. The variants change joint elimination, parallel recovery,
shared variables, plane allocation or the tail policy while retaining the same
known-key retrieval contract.

## String-key experiment

Provide a UTF-8 or byte-oriented file containing one unique key per line.
The reported Google Books workload contains 93,395,967 unique 2-gram keys.
All methods use the same seeded permutation, the same 32-class Zipfian profile
and the original string bytes during lookup. `--limit` supports smaller
correctness checks.

The [official Google Books export index](https://storage.googleapis.com/books/ngrams/books/datasetsv3.html)
provides versioned corpora. The [English 20200217 2-gram index](https://storage.googleapis.com/books/ngrams/books/20200217/eng/eng-2-ngrams_exports.html)
provides downloadable compressed shards. Raw exports contain counts across
years; extract the ngram field and deduplicate it to obtain string keys.
Reproducing the reported workload requires the same prepared key file;
different corpus versions or subsets define different workloads.

```sh
export NABU_GOOGLE_KEYS="$PWD/data/google2gram.keys"
build/benchmarks/google/google-Nabu --seed 1 --passes 5
build/benchmarks/google/google-Othello --seed 1 --passes 5
build/benchmarks/google/google-Ribbon --seed 1 --passes 5
build/benchmarks/google/google-BuRR --seed 1 --passes 5
build/benchmarks/google/google-AutoCSF --seed 1 --passes 5
build/benchmarks/google/google-VL-BuRR --seed 1 --passes 5
```

String experiments use CPU 6. Run them on a machine where that CPU is available.
The input corpus must be supplied separately.

## License

Repository-owned code is licensed under Apache-2.0. Third-party sources retain
their upstream licenses and notices.
