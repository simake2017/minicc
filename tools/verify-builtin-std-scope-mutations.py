#!/usr/bin/env python3
# 定位：内置 std shim 进解析期名字表（std 命名空间层）的突变验证（learn/83）。
# 源码锚点：src/sema/semantic_analyzer.cpp 构造函数里的内建名字预置块
#           （std 层：declval / false_type / true_type）。
# 动机：构建错误不算捕获。每个突变都必须被【观测点】抓到，缺一不算验证。
#
# ★ 观测点是 ParseScopeTable 的分类结果，不是 rc ——
#   修前 ④ 兜底（按 m_currentNamespace 逐级拼候选）对 `std::false_type` 与
#   std 内短名都能给出相同 rc 与相同日志，集成用例在突变下仍然绿；
#   真正变化的是「名字住在 std 层」这件事本身（classifyParseQualified /
#   classifyParseName 的答案）。沿用 B88 的口径：观测点不是 rc。
#
# demo：
#   ① 不预置名字（seed-dropped）⇒ classifyParseQualified("std::false_type") 掉回 0，
#        正例侧单测红
#   ② 预置到全局层而非 std 层（seeded-at-global）⇒ 全局可见短名、std 限定名查不到，
#        负例侧单测红（std 层不外溢被破坏）
# 结束后恢复源文件并重建（build-linux 与根目录 ./minicc 都重建）。
import pathlib
import subprocess

ROOT = pathlib.Path(__file__).resolve().parents[1]
SEMA = ROOT / 'src/sema/semantic_analyzer.cpp'

OLD_BLOCK = (
    '    m_parseScopes.openScope(ScopeKind::Namespace, "std", ScopeBit::Namespace);\n'
    '    m_parseScopes.declare("declval", ScopeBit::Template);\n'
    '    m_parseScopes.declare("false_type", ScopeBit::Type);\n'
    '    m_parseScopes.declare("true_type", ScopeBit::Type);\n'
    '    m_parseScopes.leave();\n'
)

MUTATIONS = [
    ('seed-dropped', OLD_BLOCK,
     '    m_parseScopes.openScope(ScopeKind::Namespace, "std", ScopeBit::Namespace);\n'
     '    m_parseScopes.declare("declval", ScopeBit::Template);\n'
     '    // 突变：不预置 false_type / true_type\n'
     '    m_parseScopes.leave();\n'),
    ('seeded-at-global-not-std', OLD_BLOCK,
     '    // 突变：短名登记到全局层，而非 std 层\n'
     '    m_parseScopes.declare("false_type", ScopeBit::Type);\n'
     '    m_parseScopes.declare("true_type", ScopeBit::Type);\n'
     '    m_parseScopes.openScope(ScopeKind::Namespace, "std", ScopeBit::Namespace);\n'
     '    m_parseScopes.declare("declval", ScopeBit::Template);\n'
     '    m_parseScopes.leave();\n'),
]


def run(args, **kwargs):
    return subprocess.run(args, cwd=ROOT, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, **kwargs)


def build_unit():
    result = run(['cmake', '--build', 'build-linux', '-j4',
                  '--target', 'unit_tests'])
    if result.returncode:
        raise RuntimeError(result.stdout.decode(errors='replace'))


def build_root():
    result = run(['./build.sh'])
    if result.returncode:
        raise RuntimeError(result.stdout.decode(errors='replace'))


original = SEMA.read_text()
try:
    for name, old, new in MUTATIONS:
        count = original.count(old)
        if count != 1:
            raise RuntimeError(f'{name}: unexpected anchor count {count}')
        SEMA.write_text(original.replace(old, new))
        build_unit()

        unit = run(['./build-linux/unit_tests',
                    '--gtest_filter=BuiltinStdScope.*'])
        if unit.returncode == 0:
            raise RuntimeError(f'{name}: unit mutation survived')
        failed = [line.strip() for line in unit.stdout.decode(errors='replace').splitlines()
                  if line.strip().startswith('[  FAILED  ] BuiltinStdScope.')]
        print(f'{name}: unit=RED failed={len(failed)} -> ' + '; '.join(failed[:2]),
              flush=True)
finally:
    SEMA.write_text(original)
    build_unit()
    build_root()
    print('restored source and rebuilt (build-linux + ./minicc)', flush=True)
