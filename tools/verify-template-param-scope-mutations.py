#!/usr/bin/env python3
# 定位：模板形参可见性收进解析期作用域表的突变验证（learn/88）。
# 源码锚点：src/sema/parse_scope.cpp 的 declare 形参负载写入与
#           lookupTemplateParam 的链遍历 / 首命中遮蔽判据。
# 动机：构建错误不算捕获。每个突变都必须被【观测点】抓到，缺一不算验证。
#
# 观测点：单测 ParseScopeTemplateParam.*（表是唯一事实源，行为在单测层可观测）。
# demo：
#   ① declare 丢掉形参负载 => 声明了也查不到形参节点
#   ② 链遍历方向反了（外层先命中） => 内层形参不再遮蔽外层
#   ③ 首命中普通声明时继续外溯 => 普通声明不再遮蔽外层模板形参
# 结束后恢复源文件并重建。
import pathlib
import subprocess

ROOT = pathlib.Path(__file__).resolve().parents[1]
SCOPE = ROOT / 'src/sema/parse_scope.cpp'

# (名字, 原片段, 替换片段, 锚点个数)
MUTATIONS = [
    ('drop-param-on-declare',
     '        info.param = param;\n',
     '        info.param = nullptr;   // 突变：形参负载不写入\n',
     1),
    ('chain-order-reversed',
     '    for (auto it = m_stack.rbegin(); it != m_stack.rend(); ++it) {\n'
     '        auto n = it->names.find(name);\n'
     '        if (n == it->names.end()) continue;\n'
     '        return n->second.param;\n'
     '    }',
     '    // 突变：链遍历方向反了（外层先命中）\n'
     '    for (auto it = m_stack.begin(); it != m_stack.end(); ++it) {\n'
     '        auto n = it->names.find(name);\n'
     '        if (n == it->names.end()) continue;\n'
     '        return n->second.param;\n'
     '    }',
     1),
    ('shadow-rule-off',
     '        return n->second.param;\n',
     '        if (n->second.param) return n->second.param;   // 突变：继续外溯\n',
     1),
]


def run(args):
    return subprocess.run(args, cwd=ROOT, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT)


def build():
    result = run(['cmake', '--build', 'build-linux', '-j6',
                  '--target', 'unit_tests'])
    if result.returncode:
        raise RuntimeError(result.stdout.decode(errors='replace'))


originals = {SCOPE: SCOPE.read_text()}
try:
    for name, old, new, expected_count in MUTATIONS:
        source_text = originals[SCOPE]
        count = source_text.count(old)
        if count != expected_count:
            raise RuntimeError(f'{name}: unexpected anchor count {count}')
        SCOPE.write_text(source_text.replace(old, new))
        build()
        unit = run(['./build-linux/unit_tests',
                    '--gtest_filter=ParseScopeTemplateParam.*'])
        if not unit.returncode or b'[  FAILED  ]' not in unit.stdout:
            raise RuntimeError(f'{name}: unit mutation survived')
        print(f'{name}: unit=RED', flush=True)
finally:
    for source, text in originals.items():
        source.write_text(text)
    build()
    print('restored source and rebuilt', flush=True)
