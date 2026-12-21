#!/usr/bin/env python3
# 定位：类内限定拼写自引用（injected-class-name 限定形态）的突变验证（learn/81）。
# 源码锚点：src/sema/semantic_analyzer.cpp 的 lookupVisibleType ② 类作用域链分类。
# 动机：构建错误不算捕获。每个突变都必须被【观测点】抓到，缺一不算验证。
#
# ★ 观测模式（沿用 verify-type-name-scope-mutations.py 的约定）：
#   'has'      正常状态日志含某标记，突变后必须消失
#   'has-not'  正常状态不含，突变后必须出现（合法程序被拒 / 非法程序被放行 / 日志漂移）
#
# demo：
#   ① self 判据退回「裸名要求」=> `A::B` 写在 B 内认不出自身：
#        命名空间内报 unknown type name 'A::B'，正例 basics_65 的字段日志消失
#   ② 限定拼写也标成 isSelfClass => 正例多打 [sema:self] A::B（B90 的零漂移口径破）
# 结束后恢复源文件并重建。
import pathlib
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
SEMA = ROOT / 'src/sema/semantic_analyzer.cpp'
CASE_65 = 'tests/lang/test_basics_65_qualified_self_type.cpp'   # 正例，rc=31

# (名字, 源文件, 原片段, 替换片段, 锚点个数, 集成用例, 模式, 期望文案)
MUTATIONS = [
    ('self-requires-bare-name', SEMA,
     '                if (registered == cls && cit->second->classType) {\n'
     '                    hit.type = cit->second->classType;\n'
     '                    hit.scope = cls;\n'
     '                    if (name == unqualifiedName(cls)) {',
     '                if (name == unqualifiedName(cls) && registered == cls\n'
     '                    && cit->second->classType) {\n'
     '                    hit.type = cit->second->classType;\n'
     '                    hit.scope = cls;\n'
     '                    if (true) {   // 突变：self 判据退回裸名要求',
     1, CASE_65, 'has', 'field: self : A::B*'),
    ('qualified-self-logs-self', SEMA,
     '                    if (name == unqualifiedName(cls)) {\n'
     '                        hit.level = 1;\n'
     '                        hit.isSelfClass = true;\n'
     '                    } else {',
     '                    if (true) {   // 突变：限定拼写也打 [sema:self]\n'
     '                        hit.level = 1;\n'
     '                        hit.isSelfClass = true;\n'
     '                    } else {',
     1, CASE_65, 'has-not', '[sema:self] A::B'),
]


def run(args, **kwargs):
    return subprocess.run(args, cwd=ROOT, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, **kwargs)


def build():
    result = run(['cmake', '--build', 'build-linux', '-j6',
                  '--target', 'minicc', 'unit_tests'])
    if result.returncode:
        raise RuntimeError(result.stdout.decode(errors='replace'))


originals = {SEMA: SEMA.read_text()}
try:
    with tempfile.TemporaryDirectory(prefix='minicc-qualified-self-mutations-') as directory:
        binary = str(pathlib.Path(directory) / 'test')
        for name, source, old, new, expected_count, case, mode, expected in MUTATIONS:
            for path, text in originals.items():
                path.write_text(text)
            count = originals[source].count(old)
            if count != expected_count:
                raise RuntimeError(f'{name}: unexpected anchor count {count}')
            source.write_text(originals[source].replace(old, new))
            build()

            unit = run(['./build-linux/unit_tests',
                        '--gtest_filter=QualifiedSelfType.*'])
            if not unit.returncode or b'[  FAILED  ]' not in unit.stdout:
                raise RuntimeError(f'{name}: unit mutation survived')

            compilation = run(['./build-linux/minicc', case, '-o', binary])
            # 剔掉预处理器回显：测试文件头注释里逐字写着期望文案，留着会让 has 永远命中。
            text = '\n'.join(
                line for line in compilation.stdout.decode(errors='replace').splitlines()
                if '[src-line]' not in line)
            if mode == 'has':
                if expected in text:
                    raise RuntimeError(f'{name}: marker survived ({expected})')
                print(f'{name}: unit=RED marker-gone({expected})', flush=True)
            else:
                if expected not in text:
                    raise RuntimeError(f'{name}: mutation survived (marker absent)')
                print(f'{name}: unit=RED marker-injected={expected}', flush=True)
finally:
    for source, text in originals.items():
        source.write_text(text)
    build()
    print('restored source and rebuilt; removed task-created mutation temporary directory',
          flush=True)
