#!/usr/bin/env python3
# 定位：类型名解析收口到作用域表的突变验证（learn/80）。
# 源码锚点：src/sema/semantic_analyzer.cpp 的 lookupVisibleType（声明语境起点）
#           与 resolveType 的模板名换算 / processClassDecl 的实例作用域补登。
# 动机：构建错误不算捕获。每个突变都必须被【观测点】抓到，缺一不算验证。
#
# ★ 观测模式（沿用 verify-member-call-arity-mutations.py 的约定）：
#   'has'      正常状态日志含某标记，突变后必须消失
#   'has-not'  正常状态不含，突变后必须出现（合法程序被拒 / 非法程序被放行）
#
# demo：
#   ① 声明语境起点退回 m_currentNamespace => 模板实例内嵌套类短名 Inner 落空，
#        tmpl_88 出现 "unknown type name 'Inner'"
#   ② 模板名不换算（tplName 直接用源码拼写）=> 命名空间内短名模板 id D<int>
#        落空，tmpl_88 出现 "no template named 'D'"
#   ③ processClassDecl 不补登实例作用域 => 模板实例内嵌套类短名 Inner 落空，
#        tmpl_88 出现 "unknown type name 'Inner'"
# 结束后恢复源文件并重建。
import pathlib
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
SEMA = ROOT / 'src/sema/semantic_analyzer.cpp'
CASE_88 = 'tests/tmpl/test_tmpl_88_type_name_scope.cpp'   # 正例，rc=127

# (名字, 源文件, 原片段, 替换片段, 锚点个数, 集成用例, 模式, 期望诊断)
MUTATIONS = [
    ('start-path-ambient', SEMA,
     '    const std::string start = m_currentClassName.empty() ? m_currentNamespace\n'
     '                                                         : m_currentClassName;\n'
     '    const std::string registered = m_parseScopes.canonical(name, start);',
     '    // 突变：起点只读运行期命名空间（丢掉声明语境）\n'
     '    const std::string start = m_currentNamespace;\n'
     '    const std::string registered = m_parseScopes.canonical(name, start);',
     1, CASE_88, 'has-not', "unknown type name 'Inner'"),
    ('template-name-not-canonical', SEMA,
     '            const std::string tplName = canonicalQualifiedName(type->name);',
     '            const std::string tplName = type->name;   // 突变：模板名不换算',
     1, CASE_88, 'has-not', "no template named 'D'"),
    ('instance-scope-not-registered', SEMA,
     '    registerClassScopeNames(decl);\n'
     '    for (auto& nested : decl->nestedClasses) {\n'
     '        processClassDecl(nested);\n'
     '    }',
     '    // 突变：不补登实例作用域\n'
     '    for (auto& nested : decl->nestedClasses) {\n'
     '        processClassDecl(nested);\n'
     '    }',
     1, CASE_88, 'has-not', "unknown type name 'Inner'"),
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
    with tempfile.TemporaryDirectory(prefix='minicc-type-name-scope-mutations-') as directory:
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
                        '--gtest_filter=TypeNameScope.*'])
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
