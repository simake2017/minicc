#!/usr/bin/env python3
# 定位：模板实参三处「写了但没人看」的突变验证（learn/77）。
# 源码锚点：
#   src/sema/semantic_analyzer.cpp 的 resolveType（模板 id 判据 hasExplicitArgs）
#   src/sema/template_instantiation.cpp 的 cloneTemplateParams（跨层默认实参固化）
#     / substituteType 的值实参支、Array 支（依赖表达式替换）
# 动机：构建错误不算捕获。每个突变都必须被【观测点】抓到，缺一不算验证。
#
# ★ 观测模式沿用 verify-nttp-literal-expr-mutations.py 的约定：
#   'run'      编译通过，运行值与期望不同（真·行为证据）
#   'has'      修复后日志含某标记，突变后必须消失
#   'has-not'  突变后某段文案必须"出现"（合法程序被拒时 rc 无从谈起）
#
# demo：
#   ① 空实参判据退场        => `S<>` 退回裸模板名，报 provide template arguments
#   ② 跨层 defaultArg 固化退场 => Outer<long>::Inner<> 的 A 悬空，2^32 存不住，rc 变
#   ③ 值实参表达式替换退场  => `Buf<M + 1>` 原样带过，报不是常量表达式
#   ④ 数组尺寸替换退场      => `int a[N]` 的 N 原样带过，报尺寸不是常量表达式
# 结束后恢复源文件并重建。
import pathlib
import resource
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
SEMA = ROOT / 'src/sema/semantic_analyzer.cpp'
INST = ROOT / 'src/sema/template_instantiation.cpp'
CASE_84 = 'tests/tmpl/test_tmpl_84_empty_template_args.cpp'   # 编译通过，rc=70
CASE_85 = 'tests/tmpl/test_tmpl_85_dependent_expr_args.cpp'   # 编译通过，rc=136

# (名字, 源文件, 原片段, 替换片段, 锚点个数, 集成用例, 模式, 期望值/诊断)
MUTATIONS = [
    ('explicit-args-flag-off', SEMA,
     '        if (type->hasExplicitArgs) {\n'
     '            // `N::B<int>` 以完整限定名查模板蓝图；作用域是身份的一部分。',
     '        if (!type->templateArgs.empty()) {   // 突变：空 <\\> 退回裸模板名\n'
     '            // `N::B<int>` 以完整限定名查模板蓝图；作用域是身份的一部分。',
     1, CASE_84, 'has-not', 'provide template arguments'),
    # ★ 固化退场的产物不是"编译不过"，而是"字段宽度悄悄变窄" —— 值小时看不出来，
    #   本用例用 2^32 把 long/int 的差别暴露成返回值差异。
    ('cross-layer-default-off', INST,
     '        if (np->hasDefault) {\n'
     '            TemplateArg& d = np->defaultArg;',
     '        if (false && np->hasDefault) {   // 突变：默认实参不随外层固化\n'
     '            TemplateArg& d = np->defaultArg;',
     1, CASE_84, 'run', 70),
    ('value-arg-expr-off', INST,
     '            } else if (arg.isValue() && arg.valueExpr) {',
     '            } else if (false && arg.isValue() && arg.valueExpr) {   // 突变：值实参表达式不替换',
     1, CASE_85, 'has-not', 'non-type template argument is not a constant expression'),
    ('array-size-expr-off', INST,
     '        if (type->arraySizeExpr) {\n'
     '            newSizeExpr = cloneExpr(type->arraySizeExpr, subst);',
     '        if (false && type->arraySizeExpr) {   // 突变：数组尺寸不替换\n'
     '            newSizeExpr = cloneExpr(type->arraySizeExpr, subst);',
     1, CASE_85, 'has-not', 'array size is not a constant expression'),
]


def run(args, **kwargs):
    return subprocess.run(args, cwd=ROOT, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, **kwargs)


def build():
    result = run(['cmake', '--build', 'build-linux', '-j6',
                  '--target', 'minicc', 'unit_tests'])
    if result.returncode:
        raise RuntimeError(result.stdout.decode(errors='replace'))


def no_core():
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))


originals = {SEMA: SEMA.read_text(), INST: INST.read_text()}
try:
    with tempfile.TemporaryDirectory(prefix='minicc-empty-targ-mutations-') as directory:
        binary = str(pathlib.Path(directory) / 'test')
        for name, source, old, new, expected_count, case, mode, expected in MUTATIONS:
            # 每轮先把所有源文件复位，避免「两个突变叠加」条件下的假阴性。
            for path, text in originals.items():
                path.write_text(text)
            count = originals[source].count(old)
            if count != expected_count:
                raise RuntimeError(f'{name}: unexpected anchor count {count}')
            source.write_text(originals[source].replace(old, new))
            build()

            unit = run(['./build-linux/unit_tests',
                        '--gtest_filter=EmptyTemplateArgs.*:DependentExprArgs.*'])
            if not unit.returncode or b'[  FAILED  ]' not in unit.stdout:
                raise RuntimeError(f'{name}: unit mutation survived')

            compilation = run(['./build-linux/minicc', case, '-o', binary])
            text = '\n'.join(
                line for line in compilation.stdout.decode(errors='replace').splitlines()
                if '[src-line]' not in line)
            if mode == 'has':
                if expected in text:
                    raise RuntimeError(f'{name}: marker survived ({expected})')
                print(f'{name}: unit=RED marker-gone({expected})', flush=True)
            elif mode == 'has-not':
                if expected not in text:
                    raise RuntimeError(f'{name}: mutation survived (no diagnostic)')
                print(f'{name}: unit=RED diagnostic={expected}', flush=True)
            else:
                if compilation.returncode:
                    raise RuntimeError(
                        f'{name}: compilation failure is not behavioral evidence\n'
                        + '\n'.join(text.splitlines()[-6:]))
                execution = run([binary], preexec_fn=no_core)
                if execution.returncode == expected:
                    raise RuntimeError(f'{name}: integration mutation survived')
                print(f'{name}: unit=RED runtime={execution.returncode}', flush=True)
finally:
    for source, text in originals.items():
        source.write_text(text)
    build()
    print('restored source and rebuilt; removed task-created mutation temporary directory',
          flush=True)
