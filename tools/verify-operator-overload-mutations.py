#!/usr/bin/env python3
# 定位：M0 运算符重载三条判据的突变验证（learn/87）。
# 源码锚点：
#   src/sema/semantic_analyzer.cpp:inferIndex 的成员 operator[] 分支
#   src/sema/semantic_analyzer.cpp:resolveBinaryOperatorOverload 的非成员候选取用
#   src/sema/semantic_analyzer.cpp:operatorSafeName 的运算符安全符号映射
# 动机：构建错误不算捕获。每个突变都必须被【观测点】抓到，缺一不算验证。
#
# demo：
#   ① operator[] 分支退场     => Vec v; v[1] 回落 at()/set() 约定，集成编译失败
#   ② 非成员候选退场          => w < v 找不到 operator<，集成编译失败
#   ③ operatorSafeName 退场   => operator* 与 operator++ 同符号，汇编重定义
# 结束后恢复源文件并重建。
import pathlib
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
SEMA = ROOT / 'src/sema/semantic_analyzer.cpp'
CASE_71 = 'tests/lang/test_basics_71_operator_overload.cpp'   # rc=127

# (名字, 原片段, 替换片段, 锚点个数)
MUTATIONS = [
    ('subscript-branch-disabled',
     '    if (classDeclaresMethodInHierarchy(actualType->name, "operator[]")) {',
     '    if (false && classDeclaresMethodInHierarchy(actualType->name, "operator[]")) {',
     1),
    ('free-candidates-disabled',
     '    auto freeCands = collectFreeOperatorCandidates(\n'
     '        opName, {leftType, rightType},',
     '    auto freeCands = collectFreeOperatorCandidates(\n'
     '        std::string(opName) + "__disabled__", {leftType, rightType},',
     1),
    ('safe-name-disabled',
     '    if (!methodName.starts_with("operator") || methodName == "operator=") {',
     '    if (true || !methodName.starts_with("operator") || methodName == "operator=") {',
     1),
]


def run(args, **kwargs):
    return subprocess.run(args, cwd=ROOT, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, **kwargs)


def build():
    result = run(['cmake', '--build', 'build-linux', '-j6',
                  '--target', 'minicc', 'unit_tests'])
    if result.returncode:
        raise RuntimeError(result.stdout.decode(errors='replace'))


original = SEMA.read_text()
try:
    with tempfile.TemporaryDirectory(prefix='minicc-operator-mutations-') as directory:
        binary = str(pathlib.Path(directory) / 'test')
        for name, old, new, expected_count in MUTATIONS:
            SEMA.write_text(original)
            count = original.count(old)
            if count != expected_count:
                raise RuntimeError(f'{name}: unexpected anchor count {count}')
            SEMA.write_text(original.replace(old, new))
            build()

            unit = run(['./build-linux/unit_tests',
                        '--gtest_filter=OperatorOverload.*'])
            if not unit.returncode or b'[  FAILED  ]' not in unit.stdout:
                raise RuntimeError(f'{name}: unit mutation survived')

            compilation = run(['./build-linux/minicc', CASE_71, '-o', binary])
            if compilation.returncode == 0:
                raise RuntimeError(f'{name}: integration mutation survived (rc=0)')
            print(f'{name}: unit=RED integration=RED(compile rc='
                  f'{compilation.returncode})', flush=True)
finally:
    SEMA.write_text(original)
    build()
    print('restored source and rebuilt; removed task-created mutation temporary directory',
          flush=True)
