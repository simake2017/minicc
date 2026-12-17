#!/usr/bin/env python3
# 定位：成员访问对象类型归一的突变验证（learn/79）。
# 源码锚点：src/sema/semantic_analyzer.cpp:SemanticAnalyzer::normalizeObjectType
#           （成员访问 inferMember 与成员调用 inferCall 共用的那一份）
# 动机：构建错误不算捕获。每个突变都必须被【观测点】抓到，缺一不算验证。
#
# ★ 观测模式（沿用 verify-member-call-arity-mutations.py 的约定）：
#   'has'      正常状态日志含某标记，突变后必须消失
#   'has-not'  正常状态不含，突变后必须出现（合法程序被拒 / 非法程序被放行）
#
# demo：
#   ① 循环改回单趟固定顺序  => const C* const 的 p->v 回到
#        "Cannot access member 'v' on non-class type 'const C*'"（tmpl_87 编不过）
#   ② derefPointer 用完不置假 => 指针无限解引用，C** 的 pp->v 静默变合法
#        （负例 63 的诊断消失）
# 结束后恢复源文件并重建。
import pathlib
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
SEMA = ROOT / 'src/sema/semantic_analyzer.cpp'
CASE_87 = 'tests/tmpl/test_tmpl_87_member_object_normalize.cpp'      # 正例，rc=63
CASE_63 = 'tests/lang/test_basics_63_member_object_double_pointer_error.cpp'  # 负例，rc=1

# (名字, 源文件, 原片段, 替换片段, 锚点个数, 集成用例, 模式, 期望值/诊断)
MUTATIONS = [
    ('single-pass-order', SEMA,
     '    TypePtr t = type;\n'
     '    while (t) {\n'
     '        if (t->isReference()) {\n'
     '            t = t->referencedType;\n'
     '        } else if (t->isConst()) {\n'
     '            t = t->stripConst();\n'
     '        } else if (derefPointer && t->isPointer()) {\n'
     '            t = t->pointeeType;\n'
     '            derefPointer = false;\n'
     '        } else {\n'
     '            break;\n'
     '        }\n'
     '    }\n'
     '    return t;',
     '    TypePtr t = type;   // 突变：单趟固定顺序（箭头 → 引用 → const）\n'
     '    if (derefPointer && t && t->isPointer()) t = t->pointeeType;\n'
     '    if (t && t->isReference()) t = t->referencedType;\n'
     '    if (t && t->isConst())     t = t->stripConst();\n'
     '    return t;',
     1, CASE_87, 'has-not', "Cannot access member 'v' on non-class type"),
    ('deref-flag-kept', SEMA,
     '            t = t->pointeeType;\n'
     '            derefPointer = false;',
     '            t = t->pointeeType;\n'
     '            // 突变：derefPointer 不置假 ⇒ 指针会被无限解引用',
     1, CASE_63, 'has', "Cannot access member 'v' on non-class type 'C*'"),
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
    with tempfile.TemporaryDirectory(prefix='minicc-obj-normalize-mutations-') as directory:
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
                        '--gtest_filter=MemberObjectNormalize.*'])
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
                print(f'{name}: unit=RED diagnostic-gone({expected})', flush=True)
            else:
                if expected not in text:
                    raise RuntimeError(f'{name}: mutation survived (diagnostic absent)')
                print(f'{name}: unit=RED diagnostic={expected}', flush=True)
finally:
    for source, text in originals.items():
        source.write_text(text)
    build()
    print('restored source and rebuilt; removed task-created mutation temporary directory',
          flush=True)
