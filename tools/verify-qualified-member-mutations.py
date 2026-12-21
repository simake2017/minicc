#!/usr/bin/env python3
# 定位：限定拼写的类内成员类型 + 不完整数据成员拒收 的突变验证（learn/82）。
# 源码锚点：src/sema/semantic_analyzer.cpp 的 lookupVisibleType ②（成员名取末段）
#           与 processClassDecl 的字段循环（不完整类判定）。
# 动机：构建错误不算捕获。每个突变都必须被【观测点】抓到，缺一不算验证。
#
# ★ 观测模式（沿用 verify-qualified-self-mutations.py 的约定）：
#   'has'      正常状态日志含某标记，突变后必须消失
#   'has-not'  正常状态不含，突变后必须出现
#   ★ 本脚本的 m2 会把单测进程重新推回栈溢出（SIGSEGV，无 gtest FAILED 摘要），
#     故单测侧判据取「进程非 0 退出」—— 崩溃本身即红。
#
# demo：
#   ① 别名 / 嵌套类分支退回用完整 name 查表 => 限定拼写落空、日志掉回 [sema:nested]，
#        正例 basics_67 的 [sema:alias] A::B::C 类作用域日志消失
#   ② 去掉不完整成员检查 => 自指值成员让 alignOf 无限递归，负例 basics_68
#        的 field has incomplete type 诊断消失（单测进程栈溢出）
# 结束后恢复源文件并重建。
import pathlib
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
SEMA = ROOT / 'src/sema/semantic_analyzer.cpp'
CASE_67 = 'tests/lang/test_basics_67_qualified_member_type.cpp'   # 正例，rc=3
CASE_68 = 'tests/lang/test_basics_68_incomplete_field_error.cpp'  # 负例，rc=1

# (名字, 源文件, 原片段, 替换片段, 锚点个数, 集成用例, 模式, 期望文案)
MUTATIONS = [
    ('alias-branch-uses-full-name', SEMA,
     '                const std::size_t sepPos = name.rfind("::");\n'
     '                const std::string member = (sepPos == std::string::npos)\n'
     '                    ? name : name.substr(sepPos + 2);\n'
     '                const std::string qualified = cls + "::" + member;\n'
     '                auto ait = cit->second->typeAliases.find(member);',
     '                const std::string member = name;   // 突变：不取末段\n'
     '                const std::string qualified = cls + "::" + name;\n'
     '                auto ait = cit->second->typeAliases.find(name);',
     1, CASE_67, 'has', "[sema:alias] A::B::C 在类 'A::B' 作用域内"),
    ('incomplete-field-not-checked', SEMA,
     '        if (valueType && valueType->isClass() && !isCompleteClass(valueType)) {',
     '        if (false && valueType && valueType->isClass()\n'
     '            && !isCompleteClass(valueType)) {   // 突变：不判完整性',
     1, CASE_68, 'has', "field has incomplete type 'A::B::C' (aka 'A::B')"),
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
    with tempfile.TemporaryDirectory(prefix='minicc-qualified-member-mutations-') as directory:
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
                        '--gtest_filter=QualifiedMemberType.*'])
            if unit.returncode == 0:
                raise RuntimeError(f'{name}: unit mutation survived')
            unit_state = ('FAILED' if b'[  FAILED  ]' in unit.stdout
                          else f'crash rc={unit.returncode}')

            compilation = run(['./build-linux/minicc', case, '-o', binary])
            # 剔掉预处理器回显：测试文件头注释里逐字写着期望文案，留着会让 has 永远命中。
            text = '\n'.join(
                line for line in compilation.stdout.decode(errors='replace').splitlines()
                if '[src-line]' not in line)
            if mode == 'has':
                if expected in text:
                    raise RuntimeError(f'{name}: marker survived ({expected})')
                print(f'{name}: unit=RED({unit_state}) marker-gone({expected})', flush=True)
            else:
                if expected not in text:
                    raise RuntimeError(f'{name}: mutation survived (marker absent)')
                print(f'{name}: unit=RED({unit_state}) marker-injected={expected}', flush=True)
finally:
    for source, text in originals.items():
        source.write_text(text)
    build()
    print('restored source and rebuilt; removed task-created mutation temporary directory',
          flush=True)
