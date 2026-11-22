#!/usr/bin/env python3
import argparse
import json
import os
from pathlib import Path
import subprocess
import time

ROOT = Path(__file__).resolve().parents[1]
METHODS = ('nabu', 'ribbon', 'burr', 'vl-burr', 'autocsf', 'stem2', 'othello')
VARIANTS = ('full', 'per-plane', 'scalar', 'no-t', 'equal-width', 'unbounded')


def main():
    parser = argparse.ArgumentParser(description='Run a construction or lookup experiment.')
    parser.add_argument('--algorithm', choices=METHODS, default='nabu')
    parser.add_argument('--variant', choices=VARIANTS, default='full')
    parser.add_argument('--dataset', default='zipfian-5-18')
    parser.add_argument('--mode', choices=('mixed', 'build'), default='mixed')
    parser.add_argument('--seed', type=int, default=1)
    parser.add_argument('--passes', type=int, default=1)
    parser.add_argument('--cpu', type=int, default=min(os.sched_getaffinity(0)))
    parser.add_argument('--check-only', action='store_true')
    parser.add_argument('--build-threads', type=int)
    parser.add_argument('--levels', type=int)
    parser.add_argument('--load', type=float)
    parser.add_argument('--last-load', type=float)
    parser.add_argument('--margin', type=int)
    parser.add_argument('--max-len', type=int)
    parser.add_argument('--build-dir', type=Path, default=ROOT / 'build')
    parser.add_argument('--output-dir', type=Path, default=ROOT / 'build/runs')
    args = parser.parse_args()
    if args.algorithm != 'nabu' and args.variant != 'full':
        parser.error('--variant is only available for nabu')
    index_options = ('levels', 'load', 'last_load', 'margin', 'max_len', 'build_threads')
    if args.algorithm != 'nabu' and any(getattr(args, key) is not None for key in index_options):
        parser.error('index options are only available for nabu')
    args.build_dir = args.build_dir.resolve()
    if args.mode == 'build' and args.check_only:
        parser.error('use mixed mode for check-only')
    if args.passes < 1 or args.seed < 0:
        parser.error('passes must be positive and seed must be nonnegative')
    binary_dir = args.build_dir / 'benchmarks/synthetic'
    if args.algorithm in ('vl-burr', 'autocsf'):
        binary, method = binary_dir / args.algorithm, []
    elif args.algorithm in ('stem2', 'othello'):
        binary, method = binary_dir / 'multiclass-experiments', ['--algorithm', args.algorithm]
    else:
        name = 'experiments' if args.variant == 'full' else f'experiments-{args.variant}'
        binary, method = binary_dir / name, ['--algorithm', args.algorithm]
    if not binary.is_file():
        parser.error(f'build the executable first: {binary}')
    command = [str(binary), *method, '--dataset', args.dataset, '--mode', args.mode,
               '--seed', str(args.seed), '--passes', str(args.passes), '--cpu', str(args.cpu)]
    if args.check_only:
        command.append('--check-only')
    for key in index_options:
        value = getattr(args, key)
        if value is not None:
            command.extend(['--' + key.replace('_', '-'), str(value)])
    args.output_dir.mkdir(parents=True, exist_ok=True)
    name = f'{time.time_ns()}-{args.algorithm}-{args.variant}'
    log = args.output_dir / f'{name}.log'
    with log.open('x') as output:
        output.write('COMMAND_JSON ' + json.dumps(command) + '\n')
        output.flush()
        result = subprocess.run(command, stdout=output, stderr=subprocess.STDOUT)
    if result.returncode:
        raise SystemExit(f'experiment exited {result.returncode}; see {log}')
    with log.open() as output:
        records = [json.loads(line.removeprefix('RESULT_JSON '))
                   for line in output if line.startswith('RESULT_JSON ')]
    if len(records) != 1:
        raise SystemExit(f'expected one result; see {log}')
    row = records[0]
    row.update(command=command, worker_log=str(log),
               run_kind='correctness' if args.check_only else 'manual')
    path = args.output_dir / f'{name}.json'
    with path.open('x') as output:
        json.dump(row, output, ensure_ascii=False, indent=2)
        output.write('\n')
    print(path)


if __name__ == '__main__':
    main()
