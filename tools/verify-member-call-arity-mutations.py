#!/usr/bin/env python3
# 定位：成员调用两条判据的突变验证（learn/78）。
# 源码锚点：
#   src/sema/semantic_analyzer.cpp:inferCall —— memberCallClass 的对象类型归一
#     （剥指针 / 剥引用 / 剥 const）
#   src/sema/semantic_analyzer.cpp:inferMember —— methodArity = expr.callArity
# 动机：构建错误不算捕获。每个突变都必须被【观测点】抓到，缺一不算验证。
#
# ★ 本批两条突变都【不改变集成用例的运行值】—— 老路径（按 callee 类型推断 +
#   inferMember）对简单形态也能答对，差别只在"判决走哪条路"与"重载选哪个"。
#   所以观测点是日志形状，不是 rc：
#   'has'      修复后日志含某标记，突变后必须消失
#   'has-not'  修复后日志不含某文案，突变后必须出现
#   两条分别在单测侧各抓一例，两侧都红才算承重。
#
# demo：
#   ① 剥引用退场   => declval<T>() 的 T&& 认不出是类，掉回 (callee type) 兜底
#   ② 元数不传    => inferMember 按裸名取首命中，把 f() 的 virtual 标记打在 f(2) 上
# 结束后恢复源文件并重建。
import pathlib
import resource
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
SEMA = ROOT / 'src/sema/semantic_analyzer.cpp'
CASE_86 = 'tests/tmpl/test_tmpl_86_member_call_arity_probe.cpp'   # 编译通过，rc=95

# (名字, 源文件, 原片段, 替换片段, 锚点个数, 集成用例, 模式, 期望值/诊断)
MUTATIONS = [
    ('strip-reference-off', SEMA,
     '        if (objType && objType->isReference()) objType = objType->referencedType;',
     '        // 突变：对象类型不剥引用（declval<T>() 给的是 T&&）',
     # 判据锚到具体那一行：Base.f(7) 的对象是普通值，不剥引用也照样走主路。
     1, CASE_86, 'has', '[call] Container.begin(0 args) → int    [class-scoped member call]'),
    # ★ 元数退场的产物不是"答错类型"，而是"在 inference 层选了另一个重载" ——
    #   带 (method, virtual) 就说明按裸名首命中，落到了 f() 上。
    ('arity-not-passed', SEMA,
     '    const int methodArity = expr.isMethodCall ? expr.callArity : -1;',
     '    const int methodArity = -1;   // 突变：不按调用点实参个数筛',
     1, CASE_86, 'has-not', '(method, virtual)'),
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


originals = {SEMA: SEMA.read_text()}
try:
    with tempfile.TemporaryDirectory(prefix='minicc-member-arity-mutations-') as directory:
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
                        '--gtest_filter=MemberCallArgs.*'])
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
                if compilation.returncode:
                    raise RuntimeError(f'{name}: compilation failure is not behavioral evidence')
                execution = run([binary], preexec_fn=no_core)
                print(f'{name}: unit=RED marker={expected} runtime={execution.returncode}',
                      flush=True)
finally:
    for source, text in originals.items():
        source.write_text(text)
    build()
    print('restored source and rebuilt; removed task-created mutation temporary directory',
          flush=True)
